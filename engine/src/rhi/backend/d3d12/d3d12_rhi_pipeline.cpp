#include "d3d12_rhi_internal.h"
#include "leisure/core/logger.h"

namespace leisure::d3d12_detail {

D3D12_SHADER_VISIBILITY ToD3D12Visibility(uint32_t stage_flags) {
  if (stage_flags == ShaderStage::Vertex) {
    return D3D12_SHADER_VISIBILITY_VERTEX;
  }
  if (stage_flags == ShaderStage::Fragment) {
    return D3D12_SHADER_VISIBILITY_PIXEL;
  }
  return D3D12_SHADER_VISIBILITY_ALL;
}

D3D12_DESCRIPTOR_RANGE_TYPE
ToD3D12RangeType(RHIDescriptorType descriptor_type) {
  switch (descriptor_type) {
  case RHIDescriptorType::UniformBuffer:
    return D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
  case RHIDescriptorType::ReadWriteStorageBuffer:
    return D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
  case RHIDescriptorType::CombinedImageSampler:
  case RHIDescriptorType::ReadOnlyStorageBuffer:
  default:
    return D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  }
}

void CollectRootSignatureRanges(
    const std::vector<RHIBindGroupLayoutBinding> &bindings,
    std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> &resource_ranges,
    std::vector<std::vector<D3D12SamplerRootRange>> &sampler_ranges,
    std::vector<uint32_t> &set_stage_flags) {
  for (const auto &binding : bindings) {
    D3D12_DESCRIPTOR_RANGE1 range{};
    range.RangeType = ToD3D12RangeType(binding.descriptor_type);
    range.NumDescriptors = binding.descriptor_count;
    range.BaseShaderRegister = binding.binding;
    range.RegisterSpace = binding.set;
    range.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE |
                  D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
    range.OffsetInDescriptorsFromTableStart =
        D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    resource_ranges[binding.set].push_back(range);
    if (binding.descriptor_type ==
        RHIDescriptorType::CombinedImageSampler) {
      const uint32_t sampler_binding =
          binding.sampler_binding == UINT32_MAX ? binding.binding
                                                : binding.sampler_binding;
      auto &set_samplers = sampler_ranges[binding.set];
      auto existing = std::find_if(
          set_samplers.begin(), set_samplers.end(),
          [sampler_binding](const D3D12SamplerRootRange &candidate) {
            return candidate.native_binding == sampler_binding;
          });
      if (existing == set_samplers.end()) {
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        range.BaseShaderRegister = sampler_binding;
        range.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        set_samplers.push_back(D3D12SamplerRootRange{
            .native_binding = sampler_binding,
            .range = range,
            .logical_bindings = {binding.binding}});
      } else {
        existing->logical_bindings.push_back(binding.binding);
      }
    }
    set_stage_flags[binding.set] |= binding.stage_flags;
  }
}

bool D3D12RHIPipeline::CreateRootSignature(const RHIPipelineDesc &desc) {
  uint32_t max_set = 0;
  for (const auto &binding : bindings_) {
    max_set = std::max(max_set, binding.set);
  }
  if (!bindings_.empty()) {
    set_layouts_.resize(max_set + 1);
  }

  std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> resource_ranges(
      set_layouts_.size());
  std::vector<std::vector<D3D12SamplerRootRange>> sampler_ranges(
      set_layouts_.size());
  std::vector<uint32_t> set_stage_flags(set_layouts_.size(), 0);
  CollectRootSignatureRanges(bindings_, resource_ranges, sampler_ranges,
                             set_stage_flags);

  std::vector<D3D12_ROOT_PARAMETER1> parameters;
  size_t sampler_parameter_count = 0;
  for (const auto &set_samplers : sampler_ranges) {
    sampler_parameter_count += set_samplers.size();
  }
  parameters.reserve(1 + set_layouts_.size() + sampler_parameter_count);
  AppendTransientRootParameter(desc, parameters);
  AppendSetRootParameters(resource_ranges, sampler_ranges, set_stage_flags,
                          parameters);

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC root_desc{};
  root_desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  root_desc.Desc_1_1.NumParameters = static_cast<UINT>(parameters.size());
  root_desc.Desc_1_1.pParameters = parameters.data();
  root_desc.Desc_1_1.Flags =
      bind_point_ == RHIPipelineBindPoint::Graphics
          ? D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
          : D3D12_ROOT_SIGNATURE_FLAG_NONE;
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3D12SerializeVersionedRootSignature(
      &root_desc, &serialized, &errors);
  if (FAILED(result)) {
    LOG_ERROR("Failed to serialize D3D12 root signature: {}",
              errors ? static_cast<const char *>(errors->GetBufferPointer())
                     : "unknown error");
    return false;
  }
  return CheckHR(device_->NativeDevice()->CreateRootSignature(
                     0, serialized->GetBufferPointer(),
                     serialized->GetBufferSize(),
                     IID_PPV_ARGS(&root_signature_)),
                 "root signature creation");
}

void D3D12RHIPipeline::AppendTransientRootParameter(
    const RHIPipelineDesc &desc,
    std::vector<D3D12_ROOT_PARAMETER1> &parameters) {
  if (transient_data_size_ > 0) {
    D3D12_ROOT_PARAMETER1 parameter{};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    uint32_t binding = desc.vertex_transient_data_binding;
    if ((desc.transient_shader_data_stage_flags & ShaderStage::Vertex) == 0 &&
        (desc.transient_shader_data_stage_flags & ShaderStage::Fragment) != 0) {
      binding = desc.fragment_transient_data_binding;
    } else if (bind_point_ == RHIPipelineBindPoint::Compute) {
      binding = desc.compute_transient_data_binding;
    }
    parameter.Descriptor.ShaderRegister = binding;
    parameter.Descriptor.RegisterSpace = 0;
    parameter.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
    parameter.ShaderVisibility =
        ToD3D12Visibility(desc.transient_shader_data_stage_flags);
    transient_data_parameter_ = static_cast<int>(parameters.size());
    parameters.push_back(parameter);
  }
}

void D3D12RHIPipeline::AppendSetRootParameters(
    const std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> &resource_ranges,
    const std::vector<std::vector<D3D12SamplerRootRange>> &sampler_ranges,
    const std::vector<uint32_t> &set_stage_flags,
    std::vector<D3D12_ROOT_PARAMETER1> &parameters) {
  for (uint32_t set = 0; set < set_layouts_.size(); ++set) {
    if (!resource_ranges[set].empty()) {
      D3D12_ROOT_PARAMETER1 parameter{};
      parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
      parameter.DescriptorTable.NumDescriptorRanges =
          static_cast<UINT>(resource_ranges[set].size());
      parameter.DescriptorTable.pDescriptorRanges =
          resource_ranges[set].data();
      parameter.ShaderVisibility = ToD3D12Visibility(set_stage_flags[set]);
      set_layouts_[set].resource_parameter =
          static_cast<int>(parameters.size());
      parameters.push_back(parameter);
    }
    for (auto &sampler : sampler_ranges[set]) {
      D3D12_ROOT_PARAMETER1 parameter{};
      parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
      parameter.DescriptorTable.NumDescriptorRanges = 1;
      parameter.DescriptorTable.pDescriptorRanges = &sampler.range;
      parameter.ShaderVisibility = ToD3D12Visibility(set_stage_flags[set]);
      const int root_parameter = static_cast<int>(parameters.size());
      for (const uint32_t logical_binding : sampler.logical_bindings) {
        set_layouts_[set].sampler_parameters[logical_binding] = root_parameter;
      }
      parameters.push_back(parameter);
    }
  }
}

D3D12_BLEND ToD3D12Blend(RHIBlendFactor factor) {
  switch (factor) {
  case RHIBlendFactor::Zero:
    return D3D12_BLEND_ZERO;
  case RHIBlendFactor::One:
    return D3D12_BLEND_ONE;
  case RHIBlendFactor::SourceColor:
    return D3D12_BLEND_SRC_COLOR;
  case RHIBlendFactor::OneMinusSourceColor:
    return D3D12_BLEND_INV_SRC_COLOR;
  case RHIBlendFactor::DestinationColor:
    return D3D12_BLEND_DEST_COLOR;
  case RHIBlendFactor::OneMinusDestinationColor:
    return D3D12_BLEND_INV_DEST_COLOR;
  case RHIBlendFactor::SourceAlpha:
    return D3D12_BLEND_SRC_ALPHA;
  case RHIBlendFactor::OneMinusSourceAlpha:
    return D3D12_BLEND_INV_SRC_ALPHA;
  case RHIBlendFactor::DestinationAlpha:
    return D3D12_BLEND_DEST_ALPHA;
  case RHIBlendFactor::OneMinusDestinationAlpha:
    return D3D12_BLEND_INV_DEST_ALPHA;
  default:
    return D3D12_BLEND_ONE;
  }
}

D3D12_BLEND_OP ToD3D12BlendOp(RHIBlendOp op) {
  switch (op) {
  case RHIBlendOp::Subtract:
    return D3D12_BLEND_OP_SUBTRACT;
  case RHIBlendOp::ReverseSubtract:
    return D3D12_BLEND_OP_REV_SUBTRACT;
  case RHIBlendOp::Min:
    return D3D12_BLEND_OP_MIN;
  case RHIBlendOp::Max:
    return D3D12_BLEND_OP_MAX;
  default:
    return D3D12_BLEND_OP_ADD;
  }
}

D3D12_COMPARISON_FUNC ToD3D12Compare(RHIDepthCompareOp op) {
  return static_cast<D3D12_COMPARISON_FUNC>(static_cast<uint32_t>(op) + 1u);
}

bool D3D12RHIPipeline::CreatePipeline(const RHIPipelineDesc &desc) {
  if (bind_point_ == RHIPipelineBindPoint::Compute) {
    return CreateComputePipelineState(desc);
  }
  auto *vertex_shader = AsD3D12<D3D12RHIShader>(desc.vertex_shader);
  auto *fragment_shader = AsD3D12<D3D12RHIShader>(desc.fragment_shader);
  if (!vertex_shader || !vertex_shader->IsValid() ||
      (!desc.color_attachments.empty() &&
       (!fragment_shader || !fragment_shader->IsValid()))) {
    return false;
  }

  std::vector<std::string> semantic_names;
  std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements;
  if (!BuildGraphicsInputLayout(desc, semantic_names, input_elements)) {
    return false;
  }

  D3D12_GRAPHICS_PIPELINE_STATE_DESC native{};
  native.pRootSignature = root_signature_.Get();
  native.VS = vertex_shader->NativeBytecode();
  if (fragment_shader) {
    native.PS = fragment_shader->NativeBytecode();
  }
  native.InputLayout = {input_elements.data(),
                        static_cast<UINT>(input_elements.size())};
  ConfigureGraphicsPipelineState(desc, native);
  return CheckHR(device_->NativeDevice()->CreateGraphicsPipelineState(
                     &native, IID_PPV_ARGS(&pipeline_state_)),
                 "graphics pipeline creation");
}

bool D3D12RHIPipeline::CreateComputePipelineState(
    const RHIPipelineDesc &desc) {
  auto *shader = AsD3D12<D3D12RHIShader>(desc.compute_shader);
  if (!shader || !shader->IsValid()) {
    return false;
  }
  D3D12_COMPUTE_PIPELINE_STATE_DESC native{};
  native.pRootSignature = root_signature_.Get();
  native.CS = shader->NativeBytecode();
  return CheckHR(device_->NativeDevice()->CreateComputePipelineState(
                     &native, IID_PPV_ARGS(&pipeline_state_)),
                 "compute pipeline creation");
}

bool D3D12RHIPipeline::BuildGraphicsInputLayout(
    const RHIPipelineDesc &desc, std::vector<std::string> &semantic_names,
    std::vector<D3D12_INPUT_ELEMENT_DESC> &input_elements) const {
  std::unordered_map<uint32_t, RHIVertexBinding> bindings;
  for (const auto &binding : desc.vertex_bindings) {
    bindings[binding.binding] = binding;
  }
  semantic_names.reserve(desc.vertex_attributes.size());
  input_elements.reserve(desc.vertex_attributes.size());
  for (const auto &attribute : desc.vertex_attributes) {
    const std::string_view semantic = attribute.GetSemanticName();
    const auto binding = bindings.find(attribute.binding);
    const DXGI_FORMAT format = ToDXGIFormat(attribute.format);
    if (semantic.empty() || binding == bindings.end() ||
        format == DXGI_FORMAT_UNKNOWN) {
      return false;
    }
    semantic_names.emplace_back(semantic);
    D3D12_INPUT_ELEMENT_DESC element{};
    element.SemanticName = semantic_names.back().c_str();
    element.SemanticIndex = attribute.semantic_index;
    element.Format = format;
    element.InputSlot = attribute.binding;
    element.AlignedByteOffset = attribute.offset;
    element.InputSlotClass = binding->second.input_rate == InputRate::Instance
                                 ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA
                                 : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    element.InstanceDataStepRate =
        binding->second.input_rate == InputRate::Instance ? 1 : 0;
    input_elements.push_back(element);
  }
  return true;
}

void D3D12RHIPipeline::ConfigureGraphicsPipelineState(
    const RHIPipelineDesc &desc,
    D3D12_GRAPHICS_PIPELINE_STATE_DESC &native) const {
  native.RasterizerState.FillMode =
      desc.polygon_mode == PolygonMode::Line ? D3D12_FILL_MODE_WIREFRAME
                                             : D3D12_FILL_MODE_SOLID;
  native.RasterizerState.CullMode =
      desc.cull_mode == CullMode::None
          ? D3D12_CULL_MODE_NONE
          : (desc.cull_mode == CullMode::Front ? D3D12_CULL_MODE_FRONT
                                               : D3D12_CULL_MODE_BACK);
  native.RasterizerState.FrontCounterClockwise =
      desc.front_face == FrontFace::CounterClockwise;
  native.RasterizerState.DepthClipEnable = TRUE;
  native.BlendState.AlphaToCoverageEnable = FALSE;
  native.BlendState.IndependentBlendEnable = TRUE;
  native.SampleMask = UINT_MAX;
  native.NumRenderTargets =
      static_cast<UINT>(desc.color_attachments.size());
  for (size_t i = 0; i < desc.color_attachments.size(); ++i) {
    const auto &source = desc.color_attachments[i];
    native.RTVFormats[i] = ToDXGIFormat(source.format);
    auto &target = native.BlendState.RenderTarget[i];
    target.BlendEnable = source.blend_enable;
    target.SrcBlend = ToD3D12Blend(source.source_color_blend_factor);
    target.DestBlend = ToD3D12Blend(source.destination_color_blend_factor);
    target.BlendOp = ToD3D12BlendOp(source.color_blend_op);
    target.SrcBlendAlpha = ToD3D12Blend(source.source_alpha_blend_factor);
    target.DestBlendAlpha =
        ToD3D12Blend(source.destination_alpha_blend_factor);
    target.BlendOpAlpha = ToD3D12BlendOp(source.alpha_blend_op);
    target.RenderTargetWriteMask = static_cast<UINT8>(source.write_mask);
  }
  native.DepthStencilState.DepthEnable = desc.depth_test_enable;
  native.DepthStencilState.DepthWriteMask =
      desc.depth_write_enable ? D3D12_DEPTH_WRITE_MASK_ALL
                              : D3D12_DEPTH_WRITE_MASK_ZERO;
  native.DepthStencilState.DepthFunc = ToD3D12Compare(desc.depth_compare_op);
  native.DepthStencilState.StencilEnable = FALSE;
  native.DSVFormat = desc.depth_attachment_format == RHIFormat::Undefined
                         ? DXGI_FORMAT_UNKNOWN
                         : DXGI_FORMAT_D32_FLOAT;
  switch (desc.topology) {
  case Topology::LineList:
    native.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    break;
  case Topology::PointList:
    native.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    break;
  default:
    native.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    break;
  }
  native.SampleDesc.Count = std::max(1u, desc.sample_count);
}

} // namespace leisure::d3d12_detail
