#include <algorithm>
#include <array>

#include "webgpu_backend.h"

namespace leisure::webgpu {
namespace {

wgpu::VertexFormat VertexFormat(RHIFormat format) {
  using V = wgpu::VertexFormat;
  switch (format) {
    case RHIFormat::R32_SFLOAT:
      return V::Float32;
    case RHIFormat::R32G32_SFLOAT:
      return V::Float32x2;
    case RHIFormat::R32G32B32_SFLOAT:
      return V::Float32x3;
    case RHIFormat::R32G32B32A32_SFLOAT:
      return V::Float32x4;
    case RHIFormat::R32G32B32A32_UINT:
      return V::Uint32x4;
    case RHIFormat::R8G8B8A8_UNORM:
      return V::Unorm8x4;
    case RHIFormat::R16G16_SFLOAT:
      return V::Float16x2;
    case RHIFormat::R16G16B16A16_SFLOAT:
      return V::Float16x4;
    default:
      return {};
  }
}

wgpu::CompareFunction Compare(RHIDepthCompareOp value) {
  using C = wgpu::CompareFunction;
  constexpr std::array values{C::Never,        C::Less,    C::Equal,
                              C::LessEqual,    C::Greater, C::NotEqual,
                              C::GreaterEqual, C::Always};
  return values[static_cast<size_t>(value)];
}

wgpu::BlendFactor Factor(RHIBlendFactor value) {
  using F = wgpu::BlendFactor;
  constexpr std::array values{F::Zero,     F::One,
                              F::Src,      F::OneMinusSrc,
                              F::Dst,      F::OneMinusDst,
                              F::SrcAlpha, F::OneMinusSrcAlpha,
                              F::DstAlpha, F::OneMinusDstAlpha};
  return values[static_cast<size_t>(value)];
}

wgpu::BlendOperation Operation(RHIBlendOp value) {
  using Op = wgpu::BlendOperation;
  constexpr std::array values{Op::Add, Op::Subtract, Op::ReverseSubtract,
                              Op::Min, Op::Max};
  return values[static_cast<size_t>(value)];
}

wgpu::TextureViewDimension Dimension(RHISampledTextureDimension dimension) {
  switch (dimension) {
    case RHISampledTextureDimension::TextureCube:
      return wgpu::TextureViewDimension::Cube;
    case RHISampledTextureDimension::Texture2DArray:
      return wgpu::TextureViewDimension::e2DArray;
    default:
      return wgpu::TextureViewDimension::e2D;
  }
}

}  // namespace

Shader::Shader(IRHIDevice* owner, const RHIShaderArtifact& artifact)
    : entry(artifact.entry_point), stage_(artifact.stage) {
  auto* device = Cast<Device>(owner);
  if (!device || artifact.target != RHIShaderTarget::WGSL ||
      artifact.source_code.empty())
    return;
  wgpu::ShaderSourceWGSL source;
  source.code = std::string_view(artifact.source_code);
  wgpu::ShaderModuleDescriptor desc;
  desc.label = std::string_view(artifact.artifact_path);
  desc.nextInChain = &source;
  handle = device->handle.CreateShaderModule(&desc);
}

Layout::Layout(IRHIDevice* owner,
               const std::vector<RHIBindGroupLayoutBinding>& bindings)
    : bindings_(bindings) {
  auto* device = Cast<Device>(owner);
  if (!device) return;
  std::vector<wgpu::BindGroupLayoutEntry> entries;
  entries.reserve(bindings.size() * 2);
  for (auto& binding : bindings_) {
    if (binding.set != 0 || binding.descriptor_count != 1) return;
    auto& entry = entries.emplace_back();
    entry.binding = binding.binding;
    entry.visibility = static_cast<wgpu::ShaderStage>(binding.stage_flags);
    switch (binding.descriptor_type) {
      case RHIDescriptorType::CombinedImageSampler: {
        entry.texture.viewDimension = Dimension(binding.texture_dimension);
        entry.texture.sampleType =
            binding.unfilterable_float
                ? wgpu::TextureSampleType::UnfilterableFloat
                : wgpu::TextureSampleType::Float;
        if (binding.sampler_binding == UINT32_MAX)
          binding.sampler_binding = binding.binding + 1;
        auto& sampler = entries.emplace_back();
        sampler.binding = binding.sampler_binding;
        sampler.visibility = entry.visibility;
        sampler.sampler.type = binding.unfilterable_float
                                   ? wgpu::SamplerBindingType::NonFiltering
                                   : wgpu::SamplerBindingType::Filtering;
        break;
      }
      case RHIDescriptorType::UniformBuffer:
        entry.buffer.type = wgpu::BufferBindingType::Uniform;
        break;
      case RHIDescriptorType::ReadOnlyStorageBuffer:
        entry.buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
        break;
      case RHIDescriptorType::ReadWriteStorageBuffer:
        entry.buffer.type = wgpu::BufferBindingType::Storage;
        break;
    }
  }
  wgpu::BindGroupLayoutDescriptor desc;
  desc.entryCount = entries.size();
  desc.entries = entries.data();
  handle = device->handle.CreateBindGroupLayout(&desc);
}

Group::Group(Layout& layout)
    : layout_(layout.handle), bindings_(layout.GetBindings()) {
  entries_.reserve(bindings_.size() * 2);
  for (const auto& binding : bindings_) {
    entries_.emplace_back().binding = binding.binding;
    if (binding.descriptor_type == RHIDescriptorType::CombinedImageSampler)
      entries_.emplace_back().binding = binding.sampler_binding;
  }
}

const RHIBindGroupLayoutBinding* Group::Find(uint32_t binding) const {
  for (const auto& info : bindings_)
    if (info.binding == binding) return &info;
  return nullptr;
}

wgpu::BindGroupEntry* Group::Entry(uint32_t binding) {
  for (auto& entry : entries_) {
    if (entry.binding == binding) {
      handle_ = nullptr;
      return &entry;
    }
  }
  return nullptr;
}

const wgpu::BindGroup& Group::Resolve(Device& device) {
  // RHI groups are writable. Materialize an immutable WebGPU snapshot only
  // when a draw needs one, and reuse it until the next write.
  if (!handle_ && layout_) {
    for (const auto& entry : entries_) {
      if (!entry.buffer && !entry.textureView && !entry.sampler) return handle_;
    }
    wgpu::BindGroupDescriptor desc;
    desc.layout = layout_;
    desc.entries = entries_.data();
    desc.entryCount = entries_.size();
    handle_ = device.handle.CreateBindGroup(&desc);
  }
  return handle_;
}

std::unique_ptr<IRHIBindGroup> Pool::AllocateBindGroup(
    IRHIBindGroupLayout* source) {
  auto* layout = Cast<Layout>(source);
  if (!layout || !layout->IsValid()) return nullptr;
  return std::make_unique<Group>(*layout);
}

std::unique_ptr<IRHIBindGroup> Pool::AllocateBindGroup(IRHIPipeline* source,
                                                       uint32_t set) {
  auto* pipeline = Cast<Pipeline>(source);
  if (!pipeline || set != 0) return nullptr;
  return AllocateBindGroup(&pipeline->layout);
}

void Pool::WriteImageSampler(IRHIBindGroup* target, uint32_t binding,
                             IRHITexture* image, IRHISampler* source) {
  auto* group = Cast<Group>(target);
  auto* texture = Cast<Texture>(image);
  auto* sampler = Cast<Sampler>(source);
  auto* info = group ? group->Find(binding) : nullptr;
  if (!texture || !sampler || !info ||
      info->descriptor_type != RHIDescriptorType::CombinedImageSampler)
    return;
  group->Entry(binding)->textureView =
      texture->SampledView(info->texture_dimension);
  group->Entry(info->sampler_binding)->sampler =
      info->unfilterable_float ? device_->nearest : sampler->handle;
}

void Pool::WriteBuffer(IRHIBindGroup* target, uint32_t binding,
                       IRHIBuffer* source, size_t offset, size_t range,
                       RHIDescriptorType type) {
  auto* group = Cast<Group>(target);
  auto* buffer = Cast<Buffer>(source);
  auto* info = group ? group->Find(binding) : nullptr;
  if (!buffer || !info || info->descriptor_type != type ||
      offset >= buffer->GetSize())
    return;
  if (!range) range = buffer->GetSize() - offset;
  if (range > buffer->GetSize() - offset) return;
  auto* entry = group->Entry(binding);
  entry->buffer = buffer->handle;
  entry->offset = offset;
  entry->size = range;
}

Pipeline::Pipeline(IRHIDevice* owner, const RHIPipelineDesc& desc)
    : layout(owner, desc.bind_group_bindings),
      transient_size(desc.transient_shader_data_size) {
  auto* device = Cast<Device>(owner);
  if (!device || !layout.IsValid() ||
      transient_size > device->limits.maxUniformBufferBindingSize)
    return;
  // Physical group 0 is reflection-driven, group 1 emulates transient push
  // data.
  const std::array groups{layout.handle, device->transient_layout};
  wgpu::PipelineLayoutDescriptor layout_desc;
  layout_desc.bindGroupLayoutCount =
      transient_size ? 2 : !desc.bind_group_bindings.empty();
  layout_desc.bindGroupLayouts = groups.data();
  auto pipeline_layout = device->handle.CreatePipelineLayout(&layout_desc);
  if (transient_size && desc.bind_group_bindings.empty()) {
    wgpu::BindGroupDescriptor empty;
    empty.layout = layout.handle;
    empty_group = device->handle.CreateBindGroup(&empty);
  }
  if (auto* shader = Cast<Shader>(desc.compute_shader)) {
    wgpu::ComputePipelineDescriptor native;
    native.layout = pipeline_layout;
    native.compute.module = shader->handle;
    native.compute.entryPoint = std::string_view(shader->entry);
    compute = device->handle.CreateComputePipeline(&native);
    return;
  }

  auto* vs = Cast<Shader>(desc.vertex_shader);
  auto* fs = Cast<Shader>(desc.fragment_shader);
  if (desc.polygon_mode != PolygonMode::Fill ||
      desc.topology > Topology::PointList)
    return;
  if (!vs || (!fs && !desc.color_attachments.empty())) return;
  wgpu::RenderPipelineDescriptor native;
  native.layout = pipeline_layout;
  native.vertex.module = vs->handle;
  native.vertex.entryPoint = std::string_view(vs->entry);
  std::vector<wgpu::VertexBufferLayout> buffers(desc.vertex_bindings.size());
  std::vector<wgpu::VertexAttribute> attributes;
  attributes.reserve(desc.vertex_attributes.size());
  for (const auto& binding : desc.vertex_bindings) {
    if (binding.binding >= buffers.size()) return;
    auto& buffer = buffers[binding.binding];
    buffer.arrayStride = binding.stride;
    buffer.stepMode = binding.input_rate == InputRate::Instance
                          ? wgpu::VertexStepMode::Instance
                          : wgpu::VertexStepMode::Vertex;
    const auto start = attributes.size();
    for (const auto& attr : desc.vertex_attributes) {
      if (attr.binding != binding.binding) continue;
      auto& output = attributes.emplace_back();
      output.shaderLocation = attr.location;
      output.offset = attr.offset;
      output.format = VertexFormat(attr.format);
      if (output.format == wgpu::VertexFormat{}) return;
    }
    buffer.attributeCount = attributes.size() - start;
    if (buffer.attributeCount) buffer.attributes = &attributes[start];
  }
  native.vertex.bufferCount = buffers.size();
  native.vertex.buffers = buffers.data();
  native.primitive.topology = desc.topology == Topology::LineList
                                  ? wgpu::PrimitiveTopology::LineList
                              : desc.topology == Topology::PointList
                                  ? wgpu::PrimitiveTopology::PointList
                                  : wgpu::PrimitiveTopology::TriangleList;
  native.primitive.cullMode =
      desc.cull_mode == CullMode::Front  ? wgpu::CullMode::Front
      : desc.cull_mode == CullMode::Back ? wgpu::CullMode::Back
                                         : wgpu::CullMode::None;
  native.primitive.frontFace = desc.front_face == FrontFace::CounterClockwise
                                   ? wgpu::FrontFace::CCW
                                   : wgpu::FrontFace::CW;
  native.multisample.count = desc.sample_count;
  wgpu::DepthStencilState depth;
  if (desc.depth_attachment_format != RHIFormat::Undefined) {
    depth.format = Format(desc.depth_attachment_format);
    depth.depthWriteEnabled = desc.depth_write_enable && desc.depth_test_enable;
    depth.depthCompare = desc.depth_test_enable ? Compare(desc.depth_compare_op)
                                                : wgpu::CompareFunction::Always;
    native.depthStencil = &depth;
  }
  wgpu::FragmentState fragment;
  std::vector<wgpu::ColorTargetState> targets(desc.color_attachments.size());
  std::vector<wgpu::BlendState> blends(targets.size());
  if (fs) {
    fragment.module = fs->handle;
    fragment.entryPoint = std::string_view(fs->entry);
    for (size_t i = 0; i < targets.size(); ++i) {
      const auto& color = desc.color_attachments[i];
      targets[i].format = Format(color.format);
      targets[i].writeMask =
          static_cast<wgpu::ColorWriteMask>(color.write_mask);
      if (color.blend_enable) {
        blends[i].color = {Operation(color.color_blend_op),
                           Factor(color.source_color_blend_factor),
                           Factor(color.destination_color_blend_factor)};
        blends[i].alpha = {Operation(color.alpha_blend_op),
                           Factor(color.source_alpha_blend_factor),
                           Factor(color.destination_alpha_blend_factor)};
        targets[i].blend = &blends[i];
      }
    }
    fragment.targetCount = targets.size();
    fragment.targets = targets.data();
    native.fragment = &fragment;
  }
  render = device->handle.CreateRenderPipeline(&native);
}

}  // namespace leisure::webgpu
