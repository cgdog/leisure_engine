#pragma once

#include "d3d12_fence_policy.h"
#include "d3d12_rhi_backend.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_constants.h"

#include <D3D12MemAlloc.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#ifndef GLFW_EXPOSE_NATIVE_WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace leisure::d3d12_detail {

using Microsoft::WRL::ComPtr;

template <typename Target, typename Interface>
Target *AsD3D12(Interface *object) noexcept {
  return RHIBackendCast<Target, RHIBackend::D3D12>(object);
}

template <typename Enum>
bool HasFlag(Enum value, Enum flag) {
  using U = std::underlying_type_t<Enum>;
  return (static_cast<U>(value) & static_cast<U>(flag)) != 0;
}

bool CheckHR(HRESULT result, std::string_view operation);
std::wstring ToWide(std::string_view value);
std::string ToUTF8(const wchar_t *value);
DXGI_FORMAT ToDXGIFormat(RHIFormat format);
uint32_t FormatBytesPerBlock(RHIFormat format);
bool IsBlockCompressed(RHIFormat format);
D3D12_RESOURCE_STATES ToD3D12TextureState(RHITextureState state);
D3D12_RESOURCE_STATES ToD3D12BufferState(RHIBufferState state);
void LogD3D12DeviceRemovedDiagnostics(ID3D12Device *device,
                                     std::string_view operation,
                                     HRESULT operation_result);

class D3D12RHIDevice;
class D3D12RHICommandBuffer;
class D3D12RHIBuffer;
class D3D12RHITexture;
class D3D12RHIPipeline;
class D3D12RHIBindGroup;
class D3D12RHIBindGroupPool;
class D3D12RHISwapchain;

struct TemporaryResource {
  D3D12MA::Allocation *allocation = nullptr;
  ComPtr<ID3D12Resource> resource;
  ~TemporaryResource() {
    resource.Reset();
    if (allocation) {
      allocation->Release();
    }
  }
};

bool CreateTemporaryBuffer(D3D12RHIDevice *device, size_t size,
                           D3D12_HEAP_TYPE heap_type,
                           D3D12_RESOURCE_STATES initial_state,
                           TemporaryResource *out);

struct DescriptorAllocation {
  D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
  D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
  uint32_t index = 0;
  uint32_t count = 0;
  explicit operator bool() const { return count != 0; }
};

class DescriptorArena {
public:
  bool Initialize(ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type,
                  uint32_t capacity, bool shader_visible) {
    type_ = type;
    capacity_ = capacity;
    cursor_ = 0;
    free_ranges_.clear();
    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = type;
    desc.NumDescriptors = capacity;
    desc.Flags = shader_visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
                                : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (!CheckHR(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)),
                 "descriptor heap creation")) {
      return false;
    }
    increment_ = device->GetDescriptorHandleIncrementSize(type);
    shader_visible_ = shader_visible;
    return true;
  }

  DescriptorAllocation Allocate(uint32_t count = 1) {
    std::lock_guard lock(mutex_);
    if (!heap_ || count == 0 || count > capacity_) {
      return {};
    }

    uint32_t index = UINT32_MAX;
    for (auto range = free_ranges_.begin(); range != free_ranges_.end();
         ++range) {
      if (range->count < count) {
        continue;
      }
      index = range->index;
      range->index += count;
      range->count -= count;
      if (range->count == 0) {
        free_ranges_.erase(range);
      }
      break;
    }
    if (index == UINT32_MAX && cursor_ <= capacity_ - count) {
      index = cursor_;
      cursor_ += count;
    }
    if (index == UINT32_MAX) {
      LOG_ERROR("D3D12 descriptor heap exhausted: type={}, used={}, "
                "requested={}, capacity={}",
                static_cast<uint32_t>(type_), cursor_, count, capacity_);
      return {};
    }
    DescriptorAllocation allocation;
    allocation.index = index;
    allocation.count = count;
    allocation.cpu = heap_->GetCPUDescriptorHandleForHeapStart();
    allocation.cpu.ptr += static_cast<SIZE_T>(index) * increment_;
    if (shader_visible_) {
      allocation.gpu = heap_->GetGPUDescriptorHandleForHeapStart();
      allocation.gpu.ptr += static_cast<UINT64>(index) * increment_;
    }
    return allocation;
  }

  void Free(const DescriptorAllocation &allocation) {
    if (!allocation || allocation.index >= capacity_ ||
        allocation.count > capacity_ - allocation.index) {
      return;
    }
    std::lock_guard lock(mutex_);
    // The ranges are already ordered and non-overlapping. The old path
    // appended one range, sorted the entire vector, and then coalesced the
    // entire vector for every bind group freed. With multiple frames in
    // flight, changing draw batches fragment this list; hundreds of frees per
    // frame therefore became progressively more expensive. Insert once and
    // merge only the two neighbours affected by this allocation.
    const auto position = std::lower_bound(
        free_ranges_.begin(), free_ranges_.end(), allocation.index,
        [](const FreeRange &range, uint32_t index) {
          return range.index < index;
        });
    auto current = free_ranges_.insert(
        position,
        FreeRange{.index = allocation.index, .count = allocation.count});
    if (current != free_ranges_.begin()) {
      auto previous = std::prev(current);
      if (previous->index + previous->count >= current->index) {
        const uint32_t end = std::max(previous->index + previous->count,
                                      current->index + current->count);
        previous->count = end - previous->index;
        current = free_ranges_.erase(current);
        current = previous;
      }
    }
    auto next = std::next(current);
    if (next != free_ranges_.end() &&
        current->index + current->count >= next->index) {
      const uint32_t end = std::max(current->index + current->count,
                                    next->index + next->count);
      current->count = end - current->index;
      free_ranges_.erase(next);
    }
    while (!free_ranges_.empty()) {
      const auto &last = free_ranges_.back();
      if (last.index + last.count != cursor_) {
        break;
      }
      cursor_ = last.index;
      free_ranges_.pop_back();
    }
  }

  ID3D12DescriptorHeap *Heap() const { return heap_.Get(); }
  uint32_t Increment() const { return increment_; }
  void Reset() {
    std::lock_guard lock(mutex_);
    cursor_ = 0;
    free_ranges_.clear();
  }

private:
  struct FreeRange {
    uint32_t index = 0;
    uint32_t count = 0;
  };

  ComPtr<ID3D12DescriptorHeap> heap_;
  D3D12_DESCRIPTOR_HEAP_TYPE type_ = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  uint32_t capacity_ = 0;
  uint32_t cursor_ = 0;
  uint32_t increment_ = 0;
  bool shader_visible_ = false;
  std::vector<FreeRange> free_ranges_;
  std::mutex mutex_;
};

} // namespace leisure::d3d12_detail
