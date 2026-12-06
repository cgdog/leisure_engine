#include "d3d12_rhi_internal.h"
#include "leisure/core/logger.h"

namespace leisure::d3d12_detail {

void D3D12RHIBindGroupPool::WriteImageSampler(
    IRHIBindGroup *bind_group, uint32_t binding, IRHITexture *texture,
    IRHISampler *sampler) {
  auto *group = AsD3D12<D3D12RHIBindGroup>(bind_group);
  auto *native_texture = AsD3D12<D3D12RHITexture>(texture);
  auto *native_sampler = AsD3D12<D3D12RHISampler>(sampler);
  if (!group || group->Pool() != this || !native_texture ||
      !native_texture->HasSRV() || !native_sampler ||
      !native_sampler->IsValid()) {
    return;
  }
  const auto resource_offset = group->ResourceOffset(binding);
  const auto sampler_handle = GetOrCreateSampler(native_sampler);
  if (!resource_offset || !sampler_handle) {
    return;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE resource = group->Resources().cpu;
  resource.ptr += static_cast<SIZE_T>(*resource_offset) * ResourceIncrement();
  device_->NativeDevice()->CopyDescriptorsSimple(
      1, resource, native_texture->SRV(),
      D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  group->SetSampler(binding, *sampler_handle);
}

void D3D12RHIBindGroupPool::WriteBuffer(
    IRHIBindGroup *bind_group, uint32_t binding, IRHIBuffer *buffer,
    size_t offset, size_t range, RHIDescriptorType descriptor_type) {
  auto *group = AsD3D12<D3D12RHIBindGroup>(bind_group);
  auto *native_buffer = AsD3D12<D3D12RHIBuffer>(buffer);
  if (!group || group->Pool() != this || !native_buffer ||
      !native_buffer->IsValid() || offset > native_buffer->GetSize()) {
    return;
  }
  const auto descriptor_offset = group->ResourceOffset(binding);
  const auto *layout_binding = group->FindBinding(binding);
  if (!descriptor_offset || !layout_binding ||
      layout_binding->descriptor_type != descriptor_type) {
    return;
  }
  if (range == 0) {
    range = native_buffer->GetSize() - offset;
  }
  if (range == 0 || range > native_buffer->GetSize() - offset) {
    return;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE destination = group->Resources().cpu;
  destination.ptr +=
      static_cast<SIZE_T>(*descriptor_offset) * ResourceIncrement();
  if (descriptor_type == RHIDescriptorType::UniformBuffer) {
    D3D12_CONSTANT_BUFFER_VIEW_DESC view{};
    view.BufferLocation = native_buffer->GPUAddress() + offset;
    view.SizeInBytes = static_cast<UINT>((range + 255u) & ~255u);
    device_->NativeDevice()->CreateConstantBufferView(&view, destination);
    return;
  }
  const uint32_t stride = native_buffer->StructureStride();
  if (stride == 0 || offset % stride != 0 || range % stride != 0) {
    LOG_ERROR("D3D12 structured-buffer descriptor requires aligned, non-zero "
              "structure_stride");
    return;
  }
  if (descriptor_type == RHIDescriptorType::ReadWriteStorageBuffer &&
      (native_buffer->NativeResource()->GetDesc().Flags &
       D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
    LOG_ERROR("Cannot bind D3D12 buffer at binding {} as a UAV because the "
              "resource was not created for unordered access",
              binding);
    return;
  }
  if (descriptor_type == RHIDescriptorType::ReadOnlyStorageBuffer) {
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_UNKNOWN;
    view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Buffer.FirstElement = offset / stride;
    view.Buffer.NumElements = static_cast<UINT>(range / stride);
    view.Buffer.StructureByteStride = stride;
    device_->NativeDevice()->CreateShaderResourceView(
        native_buffer->NativeResource(), &view, destination);
  } else if (descriptor_type ==
             RHIDescriptorType::ReadWriteStorageBuffer) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_UNKNOWN;
    view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    view.Buffer.FirstElement = offset / stride;
    view.Buffer.NumElements = static_cast<UINT>(range / stride);
    view.Buffer.StructureByteStride = stride;
    device_->NativeDevice()->CreateUnorderedAccessView(
        native_buffer->NativeResource(), nullptr, &view, destination);
  }
}

} // namespace leisure::d3d12_detail
