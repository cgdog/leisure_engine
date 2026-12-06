#pragma once

#include "d3d12_rhi_pipeline.h"

namespace leisure::d3d12_detail {

class D3D12RHIBindGroup final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIBindGroup,
                              IRHIBindGroup> {
public:
  D3D12RHIBindGroup(
      D3D12RHIBindGroupPool *pool, uint32_t set,
      std::vector<RHIBindGroupLayoutBinding> bindings,
      DescriptorAllocation resources)
      : pool_(pool), set_(set), bindings_(std::move(bindings)),
        resources_(resources) {
    uint32_t resource_offset = 0;
    for (const auto &binding : bindings_) {
      resource_offsets_[binding.binding] = resource_offset;
      resource_offset += binding.descriptor_count;
    }
  }
  bool IsValid() const override {
    return pool_ && (!bindings_.empty() ? static_cast<bool>(resources_) : true);
  }
  uint32_t Set() const { return set_; }
  const RHIBindGroupLayoutBinding *FindBinding(uint32_t binding) const {
    for (const auto &candidate : bindings_) {
      if (candidate.binding == binding) {
        return &candidate;
      }
    }
    return nullptr;
  }
  std::optional<uint32_t> ResourceOffset(uint32_t binding) const {
    auto found = resource_offsets_.find(binding);
    return found == resource_offsets_.end()
               ? std::nullopt
               : std::optional<uint32_t>(found->second);
  }
  void SetSampler(uint32_t binding, D3D12_GPU_DESCRIPTOR_HANDLE sampler) {
    sampler_handles_[binding] = sampler;
  }
  std::optional<D3D12_GPU_DESCRIPTOR_HANDLE>
  Sampler(uint32_t binding) const {
    auto found = sampler_handles_.find(binding);
    return found == sampler_handles_.end()
               ? std::nullopt
               : std::optional<D3D12_GPU_DESCRIPTOR_HANDLE>(found->second);
  }
  bool HasSamplers() const { return !sampler_handles_.empty(); }
  const DescriptorAllocation &Resources() const { return resources_; }
  DescriptorAllocation ReleaseResources() {
    DescriptorAllocation resources = resources_;
    resources_ = {};
    return resources;
  }
  D3D12RHIBindGroupPool *Pool() const { return pool_; }

private:
  D3D12RHIBindGroupPool *pool_ = nullptr;
  uint32_t set_ = 0;
  std::vector<RHIBindGroupLayoutBinding> bindings_;
  DescriptorAllocation resources_;
  std::unordered_map<uint32_t, uint32_t> resource_offsets_;
  std::unordered_map<uint32_t, D3D12_GPU_DESCRIPTOR_HANDLE> sampler_handles_;
};

class D3D12RHIBindGroupPool final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIBindGroupPool,
                              IRHIBindGroupPool> {
public:
  D3D12RHIBindGroupPool(D3D12RHIDevice *device, uint32_t max_sets)
      : device_(device), max_sets_(std::max(1u, max_sets)) {
    if (device_) {
      constexpr uint32_t kResourceDescriptorCapacity =
          D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1;
      constexpr uint32_t kSamplerDescriptorCapacity =
          D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
      const uint32_t resource_capacity = static_cast<uint32_t>(std::min<uint64_t>(
          kResourceDescriptorCapacity,
          std::max<uint64_t>(1024u, static_cast<uint64_t>(max_sets_) * 16u)));
      valid_ = resource_heap_.Initialize(
          device_->NativeDevice(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
          resource_capacity, true) &&
               sampler_heap_.Initialize(
                   device_->NativeDevice(),
                   D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER,
                   kSamplerDescriptorCapacity, true);
    }
  }
  bool IsValid() const { return valid_; }
  std::unique_ptr<IRHIBindGroup>
  AllocateBindGroup(IRHIBindGroupLayout *layout) override {
    auto *native = AsD3D12<D3D12RHIBindGroupLayout>(layout);
    if (!native || !native->IsValid()) {
      return nullptr;
    }
    const uint32_t set = native->GetBindings().empty()
                             ? 0
                             : native->GetBindings().front().set;
    return Allocate(set, native->GetBindings());
  }
  std::unique_ptr<IRHIBindGroup> AllocateBindGroup(IRHIPipeline *pipeline,
                                                    uint32_t set) override {
    auto *native = AsD3D12<D3D12RHIPipeline>(pipeline);
    if (!native || !native->IsValid()) {
      return nullptr;
    }
    return Allocate(set, native->BindingsForSet(set));
  }
  void WriteImageSampler(IRHIBindGroup *bind_group, uint32_t binding,
                         IRHITexture *texture,
                         IRHISampler *sampler) override;
  void WriteBuffer(IRHIBindGroup *bind_group, uint32_t binding,
                   IRHIBuffer *buffer, size_t offset, size_t range,
                   RHIDescriptorType descriptor_type) override;
  void Reset() override {
    resource_heap_.Reset();
    {
      std::lock_guard lock(sampler_cache_mutex_);
      sampler_heap_.Reset();
      sampler_cache_.clear();
    }
    allocated_sets_ = 0;
  }
  void FreeBindGroup(IRHIBindGroup *bind_group) override {
    if (auto *native = AsD3D12<D3D12RHIBindGroup>(bind_group)) {
      if (native->Pool() == this) {
        resource_heap_.Free(native->ReleaseResources());
        if (allocated_sets_ > 0) {
          --allocated_sets_;
        }
      }
    }
  }
  ID3D12DescriptorHeap *ResourceHeap() const { return resource_heap_.Heap(); }
  ID3D12DescriptorHeap *SamplerHeap() const { return sampler_heap_.Heap(); }
  uint32_t ResourceIncrement() const { return resource_heap_.Increment(); }

private:
  std::optional<D3D12_GPU_DESCRIPTOR_HANDLE>
  GetOrCreateSampler(D3D12RHISampler *sampler) {
    if (!sampler || !sampler->IsValid()) {
      return std::nullopt;
    }
    const D3D12SamplerCacheKey &key = sampler->CacheKey();
    std::lock_guard lock(sampler_cache_mutex_);
    if (auto found = sampler_cache_.find(key); found != sampler_cache_.end()) {
      return found->second.gpu;
    }
    DescriptorAllocation allocation = sampler_heap_.Allocate();
    if (!allocation) {
      return std::nullopt;
    }
    device_->NativeDevice()->CopyDescriptorsSimple(
        1, allocation.cpu, sampler->NativeDescriptor(),
        D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    sampler_cache_.emplace(key, allocation);
    return allocation.gpu;
  }

  std::unique_ptr<IRHIBindGroup>
  Allocate(uint32_t set,
           const std::vector<RHIBindGroupLayoutBinding> &bindings) {
    if (allocated_sets_ >= max_sets_ || bindings.empty()) {
      return nullptr;
    }
    uint32_t resource_count = 0;
    for (const auto &binding : bindings) {
      resource_count += binding.descriptor_count;
    }
    DescriptorAllocation resources = resource_heap_.Allocate(resource_count);
    if (!resources) {
      return nullptr;
    }
    ++allocated_sets_;
    return std::make_unique<D3D12RHIBindGroup>(
        this, set, bindings, resources);
  }

  D3D12RHIDevice *device_ = nullptr;
  uint32_t max_sets_ = 1;
  uint32_t allocated_sets_ = 0;
  bool valid_ = false;
  DescriptorArena resource_heap_;
  DescriptorArena sampler_heap_;
  std::mutex sampler_cache_mutex_;
  std::unordered_map<D3D12SamplerCacheKey, DescriptorAllocation,
                     D3D12SamplerCacheKeyHash>
      sampler_cache_;
};

} // namespace leisure::d3d12_detail
