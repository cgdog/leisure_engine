#pragma once

#include "d3d12_rhi_swapchain.h"

namespace leisure::d3d12_detail {

class D3D12RHIShader final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIShader,
                              IRHIShader> {
public:
  explicit D3D12RHIShader(const RHIShaderArtifact &artifact)
      : stage_(artifact.stage), bytecode_(artifact.binary) {
    if (artifact.target != RHIShaderTarget::DXIL) {
      bytecode_.clear();
    }
  }
  RHIShaderStage GetStage() const override { return stage_; }
  bool IsValid() const override { return !bytecode_.empty(); }
  D3D12_SHADER_BYTECODE NativeBytecode() const {
    return {bytecode_.data(), bytecode_.size()};
  }

private:
  RHIShaderStage stage_ = RHIShaderStage::Vertex;
  std::vector<uint8_t> bytecode_;
};

struct D3D12SamplerCacheKey {
  uint32_t filter = 0;
  uint32_t address_u = 0;
  uint32_t address_v = 0;
  uint32_t address_w = 0;
  uint32_t max_anisotropy = 0;
  uint32_t min_lod_bits = 0;
  uint32_t max_lod_bits = 0;

  bool operator==(const D3D12SamplerCacheKey &) const = default;
};

struct D3D12SamplerCacheKeyHash {
  size_t operator()(const D3D12SamplerCacheKey &key) const noexcept {
    size_t result = 0xcbf29ce484222325ull;
    const std::array<uint32_t, 7> values = {
        key.filter,        key.address_u,    key.address_v,
        key.address_w,     key.max_anisotropy,
        key.min_lod_bits,  key.max_lod_bits,
    };
    for (const uint32_t value : values) {
      result ^= static_cast<size_t>(value);
      result *= 0x100000001b3ull;
    }
    return result;
  }
};

class D3D12RHISampler final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHISampler,
                              IRHISampler> {
public:
  D3D12RHISampler(D3D12RHIDevice *device, const RHISamplerDesc &desc)
      : device_(device) {
    if (!device_) {
      return;
    }
    descriptor_ = device_->SamplerArena().Allocate();
    if (!descriptor_) {
      return;
    }
    D3D12_SAMPLER_DESC native{};
    if (desc.min_filter == RHISamplerFilter::Linear &&
        desc.mag_filter == RHISamplerFilter::Linear) {
      native.Filter = desc.max_anisotropy > 1.0f
                          ? D3D12_FILTER_ANISOTROPIC
                          : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    } else {
      native.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    }
    auto address_mode = [](RHISamplerAddressMode mode) {
      switch (mode) {
      case RHISamplerAddressMode::Repeat:
        return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
      case RHISamplerAddressMode::MirroredRepeat:
        return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
      case RHISamplerAddressMode::ClampToBorder:
        return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
      case RHISamplerAddressMode::ClampToEdge:
      default:
        return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
      }
    };
    native.AddressU = address_mode(desc.address_mode_u);
    native.AddressV = address_mode(desc.address_mode_v);
    native.AddressW = address_mode(desc.address_mode_w);
    native.MaxAnisotropy = static_cast<UINT>(
        std::clamp(desc.max_anisotropy, 1.0f, 16.0f));
    native.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    native.MinLOD = 0.0f;
    native.MaxLOD = desc.max_lod > 0.0f ? desc.max_lod : D3D12_FLOAT32_MAX;
    cache_key_ = {
        .filter = static_cast<uint32_t>(native.Filter),
        .address_u = static_cast<uint32_t>(native.AddressU),
        .address_v = static_cast<uint32_t>(native.AddressV),
        .address_w = static_cast<uint32_t>(native.AddressW),
        .max_anisotropy = native.MaxAnisotropy,
        .min_lod_bits = std::bit_cast<uint32_t>(native.MinLOD),
        .max_lod_bits = std::bit_cast<uint32_t>(native.MaxLOD),
    };
    device_->NativeDevice()->CreateSampler(&native, descriptor_.cpu);
  }
  ~D3D12RHISampler() override {
    if (device_ && descriptor_) {
      device_->SamplerArena().Free(descriptor_);
    }
  }
  bool IsValid() const override { return static_cast<bool>(descriptor_); }
  D3D12_CPU_DESCRIPTOR_HANDLE NativeDescriptor() const {
    return descriptor_.cpu;
  }
  const D3D12SamplerCacheKey &CacheKey() const { return cache_key_; }

private:
  D3D12RHIDevice *device_ = nullptr;
  DescriptorAllocation descriptor_;
  D3D12SamplerCacheKey cache_key_;
};

class D3D12RHIBindGroupLayout final
    : public RHIBackendObject<RHIBackend::D3D12,
                              D3D12RHIBindGroupLayout,
                              IRHIBindGroupLayout> {
public:
  explicit D3D12RHIBindGroupLayout(
      std::vector<RHIBindGroupLayoutBinding> bindings)
      : bindings_(std::move(bindings)) {
    std::sort(bindings_.begin(), bindings_.end(),
              [](const auto &left, const auto &right) {
                return std::tie(left.set, left.binding,
                                left.descriptor_type) <
                       std::tie(right.set, right.binding,
                                right.descriptor_type);
              });
    valid_ = std::all_of(bindings_.begin(), bindings_.end(),
                         [](const auto &binding) {
                           return binding.descriptor_count > 0;
                         });
  }
  bool IsValid() const override { return valid_; }
  const std::vector<RHIBindGroupLayoutBinding> &GetBindings() const override {
    return bindings_;
  }

private:
  std::vector<RHIBindGroupLayoutBinding> bindings_;
  bool valid_ = false;
};

struct D3D12SetRootLayout {
  int resource_parameter = -1;
  std::unordered_map<uint32_t, int> sampler_parameters;
};

struct D3D12SamplerRootRange {
  uint32_t native_binding = 0;
  D3D12_DESCRIPTOR_RANGE1 range{};
  std::vector<uint32_t> logical_bindings;
};

class D3D12RHIPipeline final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIPipeline,
                              IRHIPipeline> {
public:
  D3D12RHIPipeline(D3D12RHIDevice *device, const RHIPipelineDesc &desc)
      : device_(device), bind_point_(desc.compute_shader
                                         ? RHIPipelineBindPoint::Compute
                                         : RHIPipelineBindPoint::Graphics),
        topology_(desc.topology), transient_data_size_(
                                      desc.transient_shader_data_size),
        bindings_(desc.bind_group_bindings),
        vertex_bindings_(desc.vertex_bindings) {
    std::sort(bindings_.begin(), bindings_.end(),
              [](const auto &left, const auto &right) {
                return std::tie(left.set, left.binding,
                                left.descriptor_type) <
                       std::tie(right.set, right.binding,
                                right.descriptor_type);
              });
    if (!device_ || !CreateRootSignature(desc) || !CreatePipeline(desc)) {
      pipeline_state_.Reset();
      root_signature_.Reset();
    }
  }

  bool IsValid() const override {
    return root_signature_ && pipeline_state_;
  }
  RHIPipelineBindPoint GetBindPoint() const override { return bind_point_; }
  ID3D12PipelineState *NativePipelineState() const {
    return pipeline_state_.Get();
  }
  ID3D12RootSignature *NativeRootSignature() const {
    return root_signature_.Get();
  }
  D3D12_PRIMITIVE_TOPOLOGY NativeTopology() const {
    switch (topology_) {
    case Topology::LineList:
      return D3D_PRIMITIVE_TOPOLOGY_LINELIST;
    case Topology::PointList:
      return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
    default:
      return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    }
  }
  int TransientDataRootParameter() const {
    return transient_data_parameter_;
  }
  uint32_t TransientDataSize() const { return transient_data_size_; }
  const D3D12SetRootLayout *SetLayout(uint32_t set) const {
    return set < set_layouts_.size() ? &set_layouts_[set] : nullptr;
  }
  std::vector<RHIBindGroupLayoutBinding> BindingsForSet(uint32_t set) const {
    std::vector<RHIBindGroupLayoutBinding> result;
    for (const auto &binding : bindings_) {
      if (binding.set == set) {
        result.push_back(binding);
      }
    }
    return result;
  }
  std::optional<uint32_t> VertexStride(uint32_t binding) const {
    for (const auto &candidate : vertex_bindings_) {
      if (candidate.binding == binding) {
        return candidate.stride;
      }
    }
    return std::nullopt;
  }

private:
  bool CreateRootSignature(const RHIPipelineDesc &desc);
  bool CreatePipeline(const RHIPipelineDesc &desc);
  bool CreateComputePipelineState(const RHIPipelineDesc &desc);
  bool BuildGraphicsInputLayout(
      const RHIPipelineDesc &desc, std::vector<std::string> &semantic_names,
      std::vector<D3D12_INPUT_ELEMENT_DESC> &input_elements) const;
  void ConfigureGraphicsPipelineState(
      const RHIPipelineDesc &desc,
      D3D12_GRAPHICS_PIPELINE_STATE_DESC &native) const;
  void AppendTransientRootParameter(
      const RHIPipelineDesc &desc,
      std::vector<D3D12_ROOT_PARAMETER1> &parameters);
  void AppendSetRootParameters(
      const std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> &resource_ranges,
      const std::vector<std::vector<D3D12SamplerRootRange>> &sampler_ranges,
      const std::vector<uint32_t> &set_stage_flags,
      std::vector<D3D12_ROOT_PARAMETER1> &parameters);

  D3D12RHIDevice *device_ = nullptr;
  RHIPipelineBindPoint bind_point_ = RHIPipelineBindPoint::Graphics;
  uint32_t topology_ = Topology::TriangleList;
  uint32_t transient_data_size_ = 0;
  int transient_data_parameter_ = -1;
  std::vector<RHIBindGroupLayoutBinding> bindings_;
  std::vector<RHIVertexBinding> vertex_bindings_;
  std::vector<D3D12SetRootLayout> set_layouts_;
  ComPtr<ID3D12RootSignature> root_signature_;
  ComPtr<ID3D12PipelineState> pipeline_state_;
};

} // namespace leisure::d3d12_detail
