#include "d3d12_rhi_backend.h"
#include "d3d12_fence_policy.h"

#include "core/utf8_path.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_factory.h"
#include "render/shader_compiler.h"

#include <D3D12MemAlloc.h>
#include <d3d12.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <functional>
#include <filesystem>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace leisure {
namespace {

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

bool CheckHR(HRESULT result, [[maybe_unused]] std::string_view operation) {
  if (SUCCEEDED(result)) {
    return true;
  }
  LOG_ERROR("D3D12 {} failed (HRESULT=0x{:08x})", operation,
            static_cast<uint32_t>(result));
  return false;
}

std::wstring ToWide(std::string_view value) {
  if (value.empty()) {
    return {};
  }
  const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                        value.data(),
                                        static_cast<int>(value.size()), nullptr,
                                        0);
  if (count <= 0) {
    return std::wstring(value.begin(), value.end());
  }
  std::wstring result(static_cast<size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), count);
  return result;
}

std::string ToUTF8(const wchar_t *value) {
  if (!value || *value == L'\0') {
    return {};
  }
  const int count = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0,
                                        nullptr, nullptr);
  if (count <= 1) {
    return {};
  }
  std::string result(static_cast<size_t>(count), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), count, nullptr,
                      nullptr);
  result.pop_back();
  return result;
}

std::string D3D12DebugName(const char *narrow, const wchar_t *wide) {
  if (narrow && *narrow != '\0') {
    return narrow;
  }
  const std::string converted = ToUTF8(wide);
  return converted.empty() ? "<unnamed>" : converted;
}

void LogD3D12DeviceRemovedDiagnostics(ID3D12Device *device,
                                      [[maybe_unused]] std::string_view operation,
                                      HRESULT operation_result) {
  if (!device) {
    return;
  }
  const HRESULT reason = device->GetDeviceRemovedReason();
  const bool operation_indicates_removal =
      operation_result == DXGI_ERROR_DEVICE_REMOVED ||
      operation_result == DXGI_ERROR_DEVICE_RESET ||
      operation_result == DXGI_ERROR_DEVICE_HUNG ||
      operation_result == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
  if (!operation_indicates_removal && SUCCEEDED(reason)) {
    return;
  }
  LOG_ERROR(
      "D3D12 device failure during {} (operation=0x{:08x}, reason=0x{:08x})",
      operation, static_cast<uint32_t>(operation_result),
      static_cast<uint32_t>(reason));

  ComPtr<ID3D12DeviceRemovedExtendedData1> dred;
  if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dred)))) {
    LOG_ERROR("DRED diagnostics are unavailable for the removed device");
    return;
  }

  D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs{};
  if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput1(&breadcrumbs))) {
    const D3D12_AUTO_BREADCRUMB_NODE1 *node =
        breadcrumbs.pHeadAutoBreadcrumbNode;
    for (uint32_t node_index = 0; node && node_index < 16;
         ++node_index, node = node->pNext) {
      [[maybe_unused]] const uint32_t completed =
          node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
      LOG_ERROR(
          "DRED breadcrumb[{}]: queue='{}', list='{}', completed={}/{}",
          node_index,
          D3D12DebugName(node->pCommandQueueDebugNameA,
                         node->pCommandQueueDebugNameW),
          D3D12DebugName(node->pCommandListDebugNameA,
                         node->pCommandListDebugNameW),
          completed, node->BreadcrumbCount);
      if (node->BreadcrumbContextsCount > 0 && node->pBreadcrumbContexts) {
        [[maybe_unused]] const D3D12_DRED_BREADCRUMB_CONTEXT &context =
            node->pBreadcrumbContexts[node->BreadcrumbContextsCount - 1];
        LOG_ERROR("DRED breadcrumb context[{}]: {}", context.BreadcrumbIndex,
                  ToUTF8(context.pContextString));
      }
    }
  }

  D3D12_DRED_PAGE_FAULT_OUTPUT1 page_fault{};
  if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&page_fault)) &&
      page_fault.PageFaultVA != 0) {
    LOG_ERROR("DRED page fault GPU virtual address: 0x{:016x}",
              static_cast<uint64_t>(page_fault.PageFaultVA));
    const D3D12_DRED_ALLOCATION_NODE1 *allocation =
        page_fault.pHeadExistingAllocationNode;
    for (uint32_t index = 0; allocation && index < 16;
         ++index, allocation = allocation->pNext) {
      LOG_ERROR("DRED live allocation[{}]: '{}' (type={})", index,
                D3D12DebugName(allocation->ObjectNameA,
                               allocation->ObjectNameW),
                static_cast<uint32_t>(allocation->AllocationType));
    }
    allocation = page_fault.pHeadRecentFreedAllocationNode;
    for (uint32_t index = 0; allocation && index < 16;
         ++index, allocation = allocation->pNext) {
      LOG_ERROR("DRED recently freed allocation[{}]: '{}' (type={})", index,
                D3D12DebugName(allocation->ObjectNameA,
                               allocation->ObjectNameW),
                static_cast<uint32_t>(allocation->AllocationType));
    }
  }
}

void CALLBACK D3D12DebugMessageCallback(
    D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
    D3D12_MESSAGE_ID id, LPCSTR description, void *) {
  // An optimized clear value is an optional performance contract, not a
  // correctness requirement. The RHI exposes it explicitly; resources with
  // dynamic or unknown clear values intentionally omit the hint. Do not let
  // those two advisory IDs drown out actionable validation messages.
  if (id == D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE ||
      id == D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE) {
    return;
  }
  [[maybe_unused]] const char *message =
      description ? description : "<no description>";
  switch (severity) {
  case D3D12_MESSAGE_SEVERITY_CORRUPTION:
  case D3D12_MESSAGE_SEVERITY_ERROR:
    LOG_ERROR("D3D12 validation [{}]: {}", static_cast<uint32_t>(id), message);
    break;
  case D3D12_MESSAGE_SEVERITY_WARNING:
    LOG_WARN("D3D12 validation [{}]: {}", static_cast<uint32_t>(id), message);
    break;
  default:
    LOG_DEBUG("D3D12 validation [{}]: {}", static_cast<uint32_t>(id), message);
    break;
  }
}

DXGI_FORMAT ToDXGIFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return DXGI_FORMAT_R8_UNORM;
  case RHIFormat::R8G8B8A8_UNORM:
    return DXGI_FORMAT_R8G8B8A8_UNORM;
  case RHIFormat::R8G8B8A8_SRGB:
    return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  case RHIFormat::B8G8R8A8_UNORM:
    return DXGI_FORMAT_B8G8R8A8_UNORM;
  case RHIFormat::B8G8R8A8_SRGB:
    return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  case RHIFormat::R16G16_SFLOAT:
    return DXGI_FORMAT_R16G16_FLOAT;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return DXGI_FORMAT_R16G16B16A16_FLOAT;
  case RHIFormat::R32_SFLOAT:
    return DXGI_FORMAT_R32_FLOAT;
  case RHIFormat::R32G32_SFLOAT:
    return DXGI_FORMAT_R32G32_FLOAT;
  case RHIFormat::R32G32B32_SFLOAT:
    return DXGI_FORMAT_R32G32B32_FLOAT;
  case RHIFormat::R32G32B32A32_SFLOAT:
    return DXGI_FORMAT_R32G32B32A32_FLOAT;
  case RHIFormat::R32G32B32A32_UINT:
    return DXGI_FORMAT_R32G32B32A32_UINT;
  case RHIFormat::D32_SFLOAT:
    return DXGI_FORMAT_D32_FLOAT;
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
    return DXGI_FORMAT_BC1_UNORM;
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
    return DXGI_FORMAT_BC1_UNORM_SRGB;
  case RHIFormat::BC2_UNORM_BLOCK:
    return DXGI_FORMAT_BC2_UNORM;
  case RHIFormat::BC2_SRGB_BLOCK:
    return DXGI_FORMAT_BC2_UNORM_SRGB;
  case RHIFormat::BC3_UNORM_BLOCK:
    return DXGI_FORMAT_BC3_UNORM;
  case RHIFormat::BC3_SRGB_BLOCK:
    return DXGI_FORMAT_BC3_UNORM_SRGB;
  case RHIFormat::BC4_UNORM_BLOCK:
    return DXGI_FORMAT_BC4_UNORM;
  case RHIFormat::BC5_UNORM_BLOCK:
    return DXGI_FORMAT_BC5_UNORM;
  case RHIFormat::BC6H_UFLOAT_BLOCK:
    return DXGI_FORMAT_BC6H_UF16;
  case RHIFormat::BC6H_SFLOAT_BLOCK:
    return DXGI_FORMAT_BC6H_SF16;
  case RHIFormat::BC7_UNORM_BLOCK:
    return DXGI_FORMAT_BC7_UNORM;
  case RHIFormat::BC7_SRGB_BLOCK:
    return DXGI_FORMAT_BC7_UNORM_SRGB;
  default:
    return DXGI_FORMAT_UNKNOWN;
  }
}

uint32_t FormatBytesPerBlock(RHIFormat format) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return 1;
  case RHIFormat::R16G16_SFLOAT:
    return 4;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return 8;
  case RHIFormat::R32_SFLOAT:
    return 4;
  case RHIFormat::R32G32_SFLOAT:
    return 8;
  case RHIFormat::R32G32B32_SFLOAT:
    return 12;
  case RHIFormat::R32G32B32A32_SFLOAT:
  case RHIFormat::R32G32B32A32_UINT:
    return 16;
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
  case RHIFormat::BC4_UNORM_BLOCK:
    return 8;
  case RHIFormat::BC2_UNORM_BLOCK:
  case RHIFormat::BC2_SRGB_BLOCK:
  case RHIFormat::BC3_UNORM_BLOCK:
  case RHIFormat::BC3_SRGB_BLOCK:
  case RHIFormat::BC5_UNORM_BLOCK:
  case RHIFormat::BC6H_UFLOAT_BLOCK:
  case RHIFormat::BC6H_SFLOAT_BLOCK:
  case RHIFormat::BC7_UNORM_BLOCK:
  case RHIFormat::BC7_SRGB_BLOCK:
    return 16;
  default:
    return 4;
  }
}

bool IsBlockCompressed(RHIFormat format) {
  return format >= RHIFormat::BC1_RGB_UNORM_BLOCK &&
         format <= RHIFormat::BC7_SRGB_BLOCK;
}

D3D12_RESOURCE_STATES ToD3D12TextureState(RHITextureState state) {
  switch (state) {
  case RHITextureState::ShaderRead:
    return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  case RHITextureState::DepthRead:
    return D3D12_RESOURCE_STATE_DEPTH_READ |
           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  case RHITextureState::ShaderWrite:
    return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  case RHITextureState::ColorAttachment:
    return D3D12_RESOURCE_STATE_RENDER_TARGET;
  case RHITextureState::DepthWrite:
    return D3D12_RESOURCE_STATE_DEPTH_WRITE;
  case RHITextureState::CopySource:
    return D3D12_RESOURCE_STATE_COPY_SOURCE;
  case RHITextureState::CopyDestination:
    return D3D12_RESOURCE_STATE_COPY_DEST;
  case RHITextureState::Present:
    return D3D12_RESOURCE_STATE_PRESENT;
  case RHITextureState::Undefined:
  default:
    return D3D12_RESOURCE_STATE_COMMON;
  }
}

D3D12_RESOURCE_STATES ToD3D12BufferState(RHIBufferState state) {
  switch (state) {
  case RHIBufferState::VertexRead:
  case RHIBufferState::ConstantRead:
    return D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
  case RHIBufferState::IndexRead:
    return D3D12_RESOURCE_STATE_INDEX_BUFFER;
  case RHIBufferState::ShaderRead:
    return D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  case RHIBufferState::ShaderWrite:
    return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  case RHIBufferState::CopySource:
    return D3D12_RESOURCE_STATE_COPY_SOURCE;
  case RHIBufferState::CopyDestination:
    return D3D12_RESOURCE_STATE_COPY_DEST;
  case RHIBufferState::IndirectArgument:
    return D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
  case RHIBufferState::Undefined:
  default:
    return D3D12_RESOURCE_STATE_COMMON;
  }
}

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

class D3D12RHIDevice;
class D3D12RHICommandBuffer;
class D3D12RHIBuffer;
class D3D12RHITexture;
class D3D12RHIPipeline;
class D3D12RHIBindGroup;
class D3D12RHISwapchain;

class D3D12RHIPresentToken final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIPresentToken,
                              IRHIPresentToken> {
public:
  D3D12RHIPresentToken(D3D12RHISwapchain *owner, uint32_t image_index)
      : owner_(owner), image_index_(image_index) {}
  ~D3D12RHIPresentToken() override;

  D3D12RHISwapchain *Owner() const { return owner_; }
  uint32_t ImageIndex() const { return image_index_; }
  bool Submitted() const { return submitted_; }
  bool MarkSubmitted() {
    if (submitted_) {
      return false;
    }
    submitted_ = true;
    return true;
  }
  void Consume() { owner_ = nullptr; }

private:
  D3D12RHISwapchain *owner_ = nullptr;
  uint32_t image_index_ = 0;
  bool submitted_ = false;
};

class D3D12RHITimelineFence final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHITimelineFence,
                              IRHITimelineFence> {
public:
  D3D12RHITimelineFence(ID3D12Device *device, uint64_t initial_value) {
    if (!device || FAILED(device->CreateFence(initial_value,
                                               D3D12_FENCE_FLAG_NONE,
                                               IID_PPV_ARGS(&fence_)))) {
      return;
    }
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_) {
      fence_.Reset();
    }
  }
  ~D3D12RHITimelineFence() override {
    if (event_) {
      CloseHandle(event_);
    }
  }

  uint64_t GetCompletedValue() const override {
    return fence_ ? fence_->GetCompletedValue() : 0;
  }
  bool Wait(uint64_t value, uint64_t timeout) override {
    if (!fence_ || !event_) {
      return false;
    }
    const uint64_t completed = fence_->GetCompletedValue();
    if (completed == std::numeric_limits<uint64_t>::max()) {
      return false;
    }
    if (d3d12_detail::IsUsableCompletedFenceValue(completed, value)) {
      return true;
    }
    if (FAILED(fence_->SetEventOnCompletion(value, event_))) {
      return false;
    }
    const DWORD milliseconds = timeout == UINT64_MAX
                                   ? INFINITE
                                   : static_cast<DWORD>(std::min<uint64_t>(
                                         timeout, std::numeric_limits<DWORD>::max()));
    if (WaitForSingleObject(event_, milliseconds) != WAIT_OBJECT_0) {
      return false;
    }
    return d3d12_detail::IsUsableCompletedFenceValue(
        fence_->GetCompletedValue(), value);
  }
  bool IsValid() const { return fence_ && event_; }
  ID3D12Fence *NativeFence() const { return fence_.Get(); }

private:
  ComPtr<ID3D12Fence> fence_;
  HANDLE event_ = nullptr;
};

class D3D12RHICommandQueue final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHICommandQueue,
                              IRHICommandQueue> {
public:
  D3D12RHICommandQueue(D3D12RHIDevice *device,
                       ComPtr<ID3D12CommandQueue> queue)
      : device_(device), queue_(std::move(queue)) {}

  RHIQueueType GetType() const override { return RHIQueueType::Graphics; }
  bool Submit(const RHISubmitInfo &submit_info) override;
  bool WaitIdle() override;
  ID3D12CommandQueue *NativeQueue() const { return queue_.Get(); }

private:
  D3D12RHIDevice *device_ = nullptr;
  ComPtr<ID3D12CommandQueue> queue_;
};

class D3D12RHITimestampQueryPool final
    : public RHIBackendObject<RHIBackend::D3D12,
                              D3D12RHITimestampQueryPool,
                              IRHITimestampQueryPool> {
public:
  D3D12RHITimestampQueryPool(D3D12RHIDevice *device, uint32_t query_count);

  uint32_t GetQueryCount() const override { return query_count_; }
  double GetTimestampPeriodNanoseconds() const override {
    return period_nanoseconds_;
  }
  bool GetResults(std::vector<uint64_t> *out_ticks, uint32_t first_query,
                  uint32_t query_count) override;
  bool IsValid() const { return query_heap_ && readback_; }
  ID3D12QueryHeap *NativeHeap() const { return query_heap_.Get(); }
  ID3D12Resource *ReadbackResource() const { return readback_.Get(); }

private:
  ComPtr<ID3D12QueryHeap> query_heap_;
  ComPtr<ID3D12Resource> readback_;
  uint32_t query_count_ = 0;
  double period_nanoseconds_ = 1.0;
};

class D3D12RHIDevice final : public IRHIDevice {
public:
  explicit D3D12RHIDevice(RHIDeviceConfig config)
      : config_(std::move(config)) {}
  ~D3D12RHIDevice() override {
    if (graphics_queue_) {
      graphics_queue_->WaitIdle();
    }
    graphics_queue_.reset();
    if (allocator_) {
      allocator_->Release();
      allocator_ = nullptr;
    }
    if (info_queue_ && info_queue_callback_registered_) {
      info_queue_->UnregisterMessageCallback(info_queue_callback_cookie_);
      info_queue_callback_registered_ = false;
    }
    info_queue_.Reset();
  }

  bool Initialize() override;
  RHIBackend GetBackend() const noexcept override {
    return RHIBackend::D3D12;
  }
  TypeToken GetImplementationType() const noexcept override {
    return GetRHIImplementationType<D3D12RHIDevice>();
  }
  void WaitIdle() override {
    if (graphics_queue_) {
      graphics_queue_->WaitIdle();
    }
  }
  std::string GetDeviceName() const override { return device_name_; }
  IRHICommandQueue *GetQueue(RHIQueueType type) const override {
    return type == RHIQueueType::Graphics ? graphics_queue_.get() : nullptr;
  }
  std::unique_ptr<IRHITimelineFence>
  CreateTimelineFence(uint64_t initial_value) override {
    auto fence =
        std::make_unique<D3D12RHITimelineFence>(device_.Get(), initial_value);
    return fence->IsValid() ? std::move(fence) : nullptr;
  }
  bool SupportsTextureFormat(RHIFormat format) const override {
    return HasTextureFormatFeatures(
        GetTextureFormatFeatures(format),
        TextureFormatFeature(RHITextureFormatFeature::Sampled));
  }
  RHITextureFormatFeatureFlags
  GetTextureFormatFeatures(RHIFormat format) const override;
  RHIBackendCapabilities GetCapabilities() const override;
  RHIMemorySnapshot GetMemorySnapshot() const override;
  std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
      const RHICommandBufferDesc &desc = {}) override;
  std::unique_ptr<IRHITimestampQueryPool>
  CreateTimestampQueryPool(uint32_t query_count) override;
  bool ExecuteImmediate(
      const std::function<bool(ID3D12GraphicsCommandList *)> &record) const;
  bool CreateAllocatedResource(const D3D12MA::ALLOCATION_DESC &allocation_desc,
                               const D3D12_RESOURCE_DESC &resource_desc,
                               D3D12_RESOURCE_STATES initial_state,
                               D3D12MA::Allocation **out_allocation,
                               ID3D12Resource **out_resource,
                               const D3D12_CLEAR_VALUE *optimized_clear_value =
                                   nullptr) const {
    return allocator_ &&
           CheckHR(allocator_->CreateResource(
                       &allocation_desc, &resource_desc, initial_state,
                       optimized_clear_value, out_allocation,
                       IID_PPV_ARGS(out_resource)),
                   "D3D12MA resource creation");
  }

  ID3D12Device *NativeDevice() const { return device_.Get(); }
  IDXGIFactory6 *NativeFactory() const { return factory_.Get(); }
  IDXGIAdapter1 *NativeAdapter() const { return adapter_.Get(); }
  ID3D12CommandQueue *NativeGraphicsQueue() const {
    return graphics_queue_ ? graphics_queue_->NativeQueue() : nullptr;
  }
  DescriptorArena &RTVArena() { return rtv_arena_; }
  DescriptorArena &DSVArena() { return dsv_arena_; }
  DescriptorArena &ResourceViewArena() { return resource_view_arena_; }
  DescriptorArena &SamplerArena() { return sampler_arena_; }

private:
  RHIDeviceConfig config_;
  ComPtr<IDXGIFactory6> factory_;
  ComPtr<IDXGIAdapter1> adapter_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue1> info_queue_;
  DWORD info_queue_callback_cookie_ = 0;
  bool info_queue_callback_registered_ = false;
  D3D12MA::Allocator *allocator_ = nullptr;
  std::unique_ptr<D3D12RHICommandQueue> graphics_queue_;
  DescriptorArena rtv_arena_;
  DescriptorArena dsv_arena_;
  DescriptorArena resource_view_arena_;
  DescriptorArena sampler_arena_;
  std::string device_name_;
  uint64_t timestamp_frequency_ = 0;
};

bool D3D12RHIDevice::Initialize() {
  if (device_) {
    return true;
  }

  UINT factory_flags = 0;
  bool debug_layer_enabled = false;
  bool dred_enabled = false;
  if (config_.enable_debug_validation) {
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> dred_settings;
    if (SUCCEEDED(
            D3D12GetDebugInterface(IID_PPV_ARGS(&dred_settings)))) {
      dred_settings->SetAutoBreadcrumbsEnablement(
          D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetBreadcrumbContextEnablement(
          D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_enabled = true;
    } else {
      LOG_WARN("D3D12 DRED was requested but is unavailable");
    }
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
      debug->EnableDebugLayer();
      factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
      debug_layer_enabled = true;
    } else {
      LOG_WARN("D3D12 debug layer was requested but is unavailable");
    }
  }
  if (!CheckHR(CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&factory_)),
               "DXGI factory creation")) {
    return false;
  }

  if (config_.adapter_preference == RHIAdapterPreference::Software) {
    if (config_.adapter_index && *config_.adapter_index != 0u) {
      LOG_ERROR("D3D12 software adapter index {} is invalid; WARP is index 0",
                *config_.adapter_index);
      return false;
    }
    if (!CheckHR(factory_->EnumWarpAdapter(IID_PPV_ARGS(&adapter_)),
                 "WARP adapter enumeration")) {
      return false;
    }
    DXGI_ADAPTER_DESC1 desc{};
    adapter_->GetDesc1(&desc);
    LOG_INFO("D3D12 compatible adapter [0]: {} (software/WARP)",
             ToUTF8(desc.Description));
  } else {
    DXGI_GPU_PREFERENCE preference = DXGI_GPU_PREFERENCE_UNSPECIFIED;
    if (config_.adapter_preference ==
        RHIAdapterPreference::HighPerformance) {
      preference = DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;
    } else if (config_.adapter_preference ==
               RHIAdapterPreference::MinimumPower) {
      preference = DXGI_GPU_PREFERENCE_MINIMUM_POWER;
    }
    uint32_t compatible_index = 0;
    for (UINT native_index = 0;; ++native_index) {
      ComPtr<IDXGIAdapter1> candidate;
      const HRESULT enumeration = factory_->EnumAdapterByGpuPreference(
          native_index, preference, IID_PPV_ARGS(&candidate));
      if (enumeration == DXGI_ERROR_NOT_FOUND) {
        break;
      }
      if (FAILED(enumeration)) {
        LOG_ERROR("D3D12 adapter enumeration failed at native index {} "
                  "(HRESULT=0x{:08x})", native_index,
                  static_cast<uint32_t>(enumeration));
        return false;
      }
      DXGI_ADAPTER_DESC1 desc{};
      candidate->GetDesc1(&desc);
      if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
        continue;
      }
      if (SUCCEEDED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_12_0,
                                      __uuidof(ID3D12Device), nullptr))) {
        LOG_INFO("D3D12 compatible adapter [{}]: {} (dedicated {:.0f} MiB)",
                 compatible_index, ToUTF8(desc.Description),
                 static_cast<double>(desc.DedicatedVideoMemory) /
                     (1024.0 * 1024.0));
        if (!config_.adapter_index ||
            *config_.adapter_index == compatible_index) {
          adapter_ = std::move(candidate);
          break;
        }
        ++compatible_index;
      }
    }
  }
  if (!adapter_) {
    if (config_.adapter_index) {
      LOG_ERROR("D3D12 compatible adapter index {} was not found",
                *config_.adapter_index);
    } else {
      LOG_ERROR("No requested D3D12 adapter supports Feature Level 12_0");
    }
    return false;
  }
  if (!CheckHR(D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0,
                                 IID_PPV_ARGS(&device_)),
               "device creation")) {
    return false;
  }

  if (config_.enable_debug_validation) {
    if (SUCCEEDED(device_.As(&info_queue_))) {
      std::array<D3D12_MESSAGE_ID, 2> ignored_advisories = {
          D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
          D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
      };
      D3D12_INFO_QUEUE_FILTER storage_filter{};
      storage_filter.DenyList.NumIDs =
          static_cast<UINT>(ignored_advisories.size());
      storage_filter.DenyList.pIDList = ignored_advisories.data();
      info_queue_->AddStorageFilterEntries(&storage_filter);
      if (IsDebuggerPresent()) {
        info_queue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION,
                                        TRUE);
        info_queue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
      }
      if (SUCCEEDED(info_queue_->RegisterMessageCallback(
              &D3D12DebugMessageCallback,
              D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr,
              &info_queue_callback_cookie_))) {
        info_queue_callback_registered_ = true;
      } else {
        LOG_WARN("D3D12 InfoQueue callback registration failed");
      }
    } else {
      LOG_WARN("D3D12 InfoQueue was requested but is unavailable");
    }
    LOG_INFO("D3D12 diagnostics: DebugLayer={}, DRED={}, InfoQueue={}",
             debug_layer_enabled, dred_enabled,
             static_cast<bool>(info_queue_));
  }

  DXGI_ADAPTER_DESC1 adapter_desc{};
  adapter_->GetDesc1(&adapter_desc);
  device_name_ = ToUTF8(adapter_desc.Description);

  D3D12_COMMAND_QUEUE_DESC queue_desc{};
  queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  ComPtr<ID3D12CommandQueue> native_queue;
  if (!CheckHR(device_->CreateCommandQueue(&queue_desc,
                                           IID_PPV_ARGS(&native_queue)),
               "graphics queue creation")) {
    return false;
  }
  native_queue->GetTimestampFrequency(&timestamp_frequency_);
  graphics_queue_ =
      std::make_unique<D3D12RHICommandQueue>(this, std::move(native_queue));

  D3D12MA::ALLOCATOR_DESC allocator_desc{};
  allocator_desc.pDevice = device_.Get();
  allocator_desc.pAdapter = adapter_.Get();
  if (!CheckHR(D3D12MA::CreateAllocator(&allocator_desc, &allocator_),
               "D3D12MA allocator creation")) {
    return false;
  }

  if (!rtv_arena_.Initialize(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
                             16384, false) ||
      !dsv_arena_.Initialize(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
                             8192, false) ||
      !resource_view_arena_.Initialize(
          device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 65536,
          false) ||
      !sampler_arena_.Initialize(device_.Get(),
                                 D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 8192,
                                 false)) {
    return false;
  }

  LOG_INFO("Initialized D3D12 device: {}{}", device_name_,
           config_.adapter_preference == RHIAdapterPreference::Software
               ? " (software/WARP)"
               : "");
  return true;
}

RHITextureFormatFeatureFlags
D3D12RHIDevice::GetTextureFormatFeatures(RHIFormat format) const {
  const DXGI_FORMAT native_format = ToDXGIFormat(format);
  if (!device_ || native_format == DXGI_FORMAT_UNKNOWN) {
    return 0;
  }
  D3D12_FEATURE_DATA_FORMAT_SUPPORT support{native_format};
  if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,
                                          &support, sizeof(support)))) {
    return 0;
  }
  RHITextureFormatFeatureFlags result = 0;
  if (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) {
    result |= TextureFormatFeature(RHITextureFormatFeature::Sampled);
  }
  if (format == RHIFormat::D32_SFLOAT) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT sampled_depth{DXGI_FORMAT_R32_FLOAT};
    if (SUCCEEDED(device_->CheckFeatureSupport(
            D3D12_FEATURE_FORMAT_SUPPORT, &sampled_depth,
            sizeof(sampled_depth))) &&
        (sampled_depth.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)) {
      result |= TextureFormatFeature(RHITextureFormatFeature::Sampled) |
                TextureFormatFeature(
                    RHITextureFormatFeature::LinearFiltering);
    }
  }
  if (support.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) {
    result |= TextureFormatFeature(RHITextureFormatFeature::ColorAttachment);
  }
  if (support.Support1 & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL) {
    result |= TextureFormatFeature(RHITextureFormatFeature::DepthAttachment);
  }
  if (support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) {
    result |= TextureFormatFeature(RHITextureFormatFeature::Storage);
  }
  if (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) {
    result |= TextureFormatFeature(RHITextureFormatFeature::LinearFiltering);
  }
  result |= TextureFormatFeature(RHITextureFormatFeature::TransferSrc) |
            TextureFormatFeature(RHITextureFormatFeature::TransferDst) |
            TextureFormatFeature(RHITextureFormatFeature::BlitSrc) |
            TextureFormatFeature(RHITextureFormatFeature::BlitDst);
  return result;
}

RHIBackendCapabilities D3D12RHIDevice::GetCapabilities() const {
  RHIBackendCapabilities capabilities{};
  if (!device_) {
    return capabilities;
  }
  capabilities.supports_compute = true;
  capabilities.supports_buffer_readback = true;
  capabilities.supports_texture_readback = true;
  capabilities.supports_depth_sampling =
      SupportsTextureFormat(RHIFormat::D32_SFLOAT);
  capabilities.supports_mrt = true;
  capabilities.supports_timestamp_queries = timestamp_frequency_ != 0;
  capabilities.supports_secondary_command_buffers = true;
  capabilities.supports_swapchain_capture = true;
  capabilities.supports_compressed_texture_family_bc = true;
  capabilities.max_color_attachments = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
  capabilities.max_texture_dimension_2d = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
  capabilities.max_storage_buffer_range = 128ull * 1024ull * 1024ull;
  capabilities.min_storage_buffer_offset_alignment = 1;
  return capabilities;
}

RHIMemorySnapshot D3D12RHIDevice::GetMemorySnapshot() const {
  RHIMemorySnapshot snapshot;
  if (!allocator_) {
    return snapshot;
  }
  D3D12MA::Budget local{};
  D3D12MA::Budget non_local{};
  allocator_->GetBudget(&local, &non_local);
  snapshot.available = true;
  snapshot.allocator_details_available = true;
  snapshot.usage_bytes = local.UsageBytes + non_local.UsageBytes;
  snapshot.budget_bytes = local.BudgetBytes + non_local.BudgetBytes;
  snapshot.allocator_block_bytes =
      local.Stats.BlockBytes + non_local.Stats.BlockBytes;
  snapshot.allocator_allocation_bytes =
      local.Stats.AllocationBytes + non_local.Stats.AllocationBytes;
  snapshot.allocation_count =
      static_cast<uint64_t>(local.Stats.AllocationCount) +
      non_local.Stats.AllocationCount;
  snapshot.block_count = static_cast<uint64_t>(local.Stats.BlockCount) +
                         non_local.Stats.BlockCount;
  return snapshot;
}

bool D3D12RHIDevice::ExecuteImmediate(
    const std::function<bool(ID3D12GraphicsCommandList *)> &record) const {
  if (!device_ || !graphics_queue_ || !record) {
    return false;
  }
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                             IID_PPV_ARGS(&allocator))) ||
      FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                        allocator.Get(), nullptr,
                                        IID_PPV_ARGS(&list)))) {
    return false;
  }
  if (!record(list.Get()) || FAILED(list->Close())) {
    return false;
  }
  ID3D12CommandList *lists[] = {list.Get()};
  NativeGraphicsQueue()->ExecuteCommandLists(1, lists);
  auto fence = std::make_unique<D3D12RHITimelineFence>(device_.Get(), 0);
  if (!fence->IsValid() ||
      FAILED(NativeGraphicsQueue()->Signal(fence->NativeFence(), 1))) {
    return false;
  }
  return fence->Wait(1, UINT64_MAX);
}

class D3D12RHICommandBuffer final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHICommandBuffer,
                              IRHICommandBuffer> {
public:
  D3D12RHICommandBuffer(D3D12RHIDevice *device,
                        const RHICommandBufferDesc &desc)
      : device_(device), desc_(desc) {
    const D3D12_COMMAND_LIST_TYPE native_type =
        desc_.level == RHICommandBufferLevel::Secondary
            ? D3D12_COMMAND_LIST_TYPE_BUNDLE
            : D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (!device_ ||
        FAILED(device_->NativeDevice()->CreateCommandAllocator(
            native_type, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device_->NativeDevice()->CreateCommandList(
            0, native_type, allocator_.Get(), nullptr,
            IID_PPV_ARGS(&list_)))) {
      return;
    }
    list_->Close();
  }
  ~D3D12RHICommandBuffer() override = default;

  bool Begin(const RHICommandBufferBeginInfo &begin_info = {}) override {
    if (recording_) {
      return false;
    }
    if (desc_.level == RHICommandBufferLevel::Primary) {
      if (begin_info.primary) {
        return false;
      }
    } else {
      auto *primary = AsD3D12<D3D12RHICommandBuffer>(begin_info.primary);
      if (!primary || primary == this ||
          primary->GetLevel() != RHICommandBufferLevel::Primary ||
          primary->device_ != device_ || !primary->recording_ ||
          primary->active_rendering_contents_ !=
              RHIRenderingContents::SecondaryCommandBuffers) {
        return false;
      }
    }
    if (!allocator_ || !list_ || FAILED(allocator_->Reset()) ||
        FAILED(list_->Reset(allocator_.Get(), nullptr))) {
      return false;
    }
    recording_ = true;
    closed_ = false;
    current_pipeline_ = nullptr;
    active_color_textures_.clear();
    active_depth_texture_ = nullptr;
    active_swapchain_ = nullptr;
    active_swapchain_rtv_ = {};
    discard_texture_colors_on_end_ = false;
    discard_texture_depth_on_end_ = false;
    active_rendering_contents_ = RHIRenderingContents::Inline;
    debug_label_depth_ = 0;
    has_bundle_viewport_ = false;
    has_bundle_scissor_ = false;
    bundle_descriptor_heap_count_ = 0;
    transient_allocations_.clear();
    for (auto &page : transient_pages_) {
      page->cursor = 0;
    }
    return true;
  }
  RHICommandBufferLevel GetLevel() const override { return desc_.level; }
  bool End() override {
    if (!recording_ || debug_label_depth_ != 0 ||
        !CheckHR(list_->Close(), desc_.level == RHICommandBufferLevel::Secondary
                                     ? "D3D12 bundle close"
                                     : "D3D12 command list close")) {
      return false;
    }
    recording_ = false;
    closed_ = true;
    return true;
  }
  bool Clear(const float clear_color[4]) override;
  bool BeginDebugLabel(std::string_view label) override {
    if (!recording_ || !list_ || label.empty()) {
      return false;
    }
    const std::string label_text(label);
    list_->BeginEvent(1u, label_text.c_str(),
                      static_cast<UINT>(label_text.size() + 1u));
    ++debug_label_depth_;
    return true;
  }
  bool EndDebugLabel() override {
    if (!recording_ || !list_ || debug_label_depth_ == 0) {
      return false;
    }
    list_->EndEvent();
    --debug_label_depth_;
    return true;
  }
  bool BeginSwapchainRendering(IRHISwapchain *swapchain, uint32_t image_index,
                               const float *clear_color,
                               bool use_depth_attachment,
                               RHIRenderingContents contents) override;
  bool BeginSwapchainRendering(
      IRHISwapchain *swapchain, uint32_t image_index,
      const RHIAttachmentOps &color_ops, bool use_depth_attachment,
      const RHIAttachmentOps &depth_ops,
      RHIRenderingContents contents) override;
  bool EndSwapchainRendering(IRHISwapchain *swapchain,
                             uint32_t image_index) override;
  bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer *> &command_buffers) override;
  void SetSwapchainDepthAttachment(IRHISwapchain *swapchain,
                                   bool enabled) override;
  bool BindPipeline(IRHIPipeline *pipeline) override;
  bool BindVertexBuffer(uint32_t binding, IRHIBuffer *buffer,
                        uint64_t offset) override;
  bool BindIndexBuffer(IRHIBuffer *buffer, uint64_t offset) override;
  bool SetViewport(float x, float y, float width, float height,
                   float min_depth, float max_depth) override;
  bool SetScissor(int32_t x, int32_t y, uint32_t width,
                  uint32_t height) override;
  bool SetTransientShaderData(IRHIPipeline *pipeline, uint32_t stage_flags,
                              uint32_t offset, uint32_t size,
                              const void *data) override;
  bool Draw(uint32_t vertex_count, uint32_t instance_count,
            uint32_t first_vertex, uint32_t first_instance) override;
  bool DrawIndexed(uint32_t index_count, uint32_t instance_count,
                   uint32_t first_index, int32_t vertex_offset,
                   uint32_t first_instance) override;
  bool BindBindGroup(IRHIPipeline *pipeline, IRHIBindGroup *bind_group,
                     uint32_t set_index) override;
  bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                uint32_t group_count_z) override;
  bool ComputeMemoryBarrier() override {
    if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
      return false;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    list_->ResourceBarrier(1, &barrier);
    return true;
  }
  bool ResourceBarrier(
      const std::vector<RHITextureBarrier> &texture_barriers,
      const std::vector<RHIBufferBarrier> &buffer_barriers,
      const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) override;
  bool ResetTimestampQueries(IRHITimestampQueryPool *, uint32_t,
                             uint32_t) override {
    return desc_.level == RHICommandBufferLevel::Primary && recording_;
  }
  bool WriteTimestamp(IRHITimestampQueryPool *query_pool,
                      uint32_t query_index) override;
  bool ResolveTimestampQueries(IRHITimestampQueryPool *query_pool,
                               uint32_t first_query,
                               uint32_t query_count) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                           uint32_t width, uint32_t height,
                           float clear_depth,
                           RHIRenderingContents contents) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                           uint32_t width, uint32_t height,
                           const RHIAttachmentOps &depth_ops,
                           RHIRenderingContents contents) override;
  bool EndDepthRendering(IRHITexture *texture, uint32_t layer) override;
  bool BeginTextureRendering(IRHITexture *color_texture,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height, const float *clear_color,
                             float clear_depth,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(IRHITexture *color_texture,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height,
                             const RHIAttachmentOps &color_ops,
                             const RHIAttachmentOps &depth_ops,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture, uint32_t width, uint32_t height,
      const float *clear_color, float clear_depth,
      RHIRenderingContents contents) override;
  bool BeginTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture, uint32_t width, uint32_t height,
      const RHIAttachmentOps &color_ops,
      const RHIAttachmentOps &depth_ops,
      RHIRenderingContents contents) override;
  bool EndTextureRendering(IRHITexture *color_texture,
                           IRHITexture *depth_texture) override;
  bool EndTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture) override;
  void Reset() override {
    recording_ = false;
    closed_ = false;
    debug_label_depth_ = 0;
  }

  bool IsClosed() const { return closed_ && list_; }
  ID3D12GraphicsCommandList *NativeList() const { return list_.Get(); }

private:
  struct TransientPage {
    D3D12MA::Allocation *allocation = nullptr;
    ComPtr<ID3D12Resource> resource;
    uint8_t *mapped = nullptr;
    size_t capacity = 0;
    size_t cursor = 0;
    ~TransientPage() {
      if (resource && mapped) {
        resource->Unmap(0, nullptr);
      }
      resource.Reset();
      if (allocation) {
        allocation->Release();
      }
    }
  };
  struct TransientAllocation {
    uint8_t *cpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    uint32_t size = 0;
  };
  bool AllocateTransient(uint32_t size, TransientAllocation *out);

  D3D12RHIDevice *device_ = nullptr;
  RHICommandBufferDesc desc_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  std::vector<D3D12RHITexture *> active_color_textures_;
  D3D12RHITexture *active_depth_texture_ = nullptr;
  uint32_t active_depth_layer_ = 0;
  D3D12RHISwapchain *active_swapchain_ = nullptr;
  uint32_t active_swapchain_image_ = 0;
  D3D12_CPU_DESCRIPTOR_HANDLE active_swapchain_rtv_{};
  bool swapchain_depth_enabled_ = true;
  bool discard_swapchain_color_on_end_ = false;
  bool discard_swapchain_depth_on_end_ = false;
  bool discard_texture_colors_on_end_ = false;
  bool discard_texture_depth_on_end_ = false;
  D3D12RHIPipeline *current_pipeline_ = nullptr;
  std::vector<std::unique_ptr<TransientPage>> transient_pages_;
  std::unordered_map<D3D12RHIPipeline *, TransientAllocation>
      transient_allocations_;
  bool recording_ = false;
  bool closed_ = false;
  uint32_t debug_label_depth_ = 0;
  bool has_bundle_viewport_ = false;
  bool has_bundle_scissor_ = false;
  D3D12_VIEWPORT bundle_viewport_{};
  D3D12_RECT bundle_scissor_{};
  std::array<ID3D12DescriptorHeap *, 2> bundle_descriptor_heaps_{};
  UINT bundle_descriptor_heap_count_ = 0;
  RHIRenderingContents active_rendering_contents_ =
      RHIRenderingContents::Inline;
};

bool D3D12RHICommandQueue::Submit(const RHISubmitInfo &submit_info) {
  if (!queue_ || submit_info.command_buffers.empty()) {
    return false;
  }
  auto *present_token =
      AsD3D12<D3D12RHIPresentToken>(submit_info.present_token);
  if (submit_info.present_token &&
      (!present_token || present_token->Submitted())) {
    return false;
  }
  for (const RHIFencePoint &point : submit_info.wait_fences) {
    auto *fence = AsD3D12<D3D12RHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    const HRESULT result = queue_->Wait(fence->NativeFence(), point.value);
    if (FAILED(result)) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "queue fence wait", result);
      return false;
    }
  }
  std::vector<ID3D12CommandList *> lists;
  lists.reserve(submit_info.command_buffers.size());
  for (IRHICommandBuffer *command_buffer : submit_info.command_buffers) {
    auto *native = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
    if (!native || native->GetLevel() != RHICommandBufferLevel::Primary ||
        !native->IsClosed()) {
      return false;
    }
    lists.push_back(native->NativeList());
  }
  queue_->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());
  for (const RHIFencePoint &point : submit_info.signal_fences) {
    auto *fence = AsD3D12<D3D12RHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    const HRESULT result = queue_->Signal(fence->NativeFence(), point.value);
    if (FAILED(result)) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "queue fence signal", result);
      return false;
    }
  }
  return !present_token || present_token->MarkSubmitted();
}

bool D3D12RHICommandQueue::WaitIdle() {
  if (!queue_ || !device_) {
    return false;
  }
  auto fence = device_->CreateTimelineFence(0);
  auto *native = AsD3D12<D3D12RHITimelineFence>(fence.get());
  if (!native) {
    return false;
  }
  const HRESULT result = queue_->Signal(native->NativeFence(), 1);
  if (FAILED(result)) {
    LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                     "queue idle signal", result);
    return false;
  }
  return native->Wait(1, UINT64_MAX);
}

std::unique_ptr<IRHICommandBuffer> D3D12RHIDevice::CreateCommandBuffer(
    const RHICommandBufferDesc &desc) {
  auto result = std::make_unique<D3D12RHICommandBuffer>(this, desc);
  return result->NativeList() ? std::move(result) : nullptr;
}

D3D12RHITimestampQueryPool::D3D12RHITimestampQueryPool(
    D3D12RHIDevice *device, uint32_t query_count)
    : query_count_(query_count) {
  if (!device || query_count == 0) {
    return;
  }
  D3D12_QUERY_HEAP_DESC heap_desc{};
  heap_desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
  heap_desc.Count = query_count;
  if (FAILED(device->NativeDevice()->CreateQueryHeap(
          &heap_desc, IID_PPV_ARGS(&query_heap_)))) {
    return;
  }
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = static_cast<UINT64>(query_count) * sizeof(uint64_t);
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12_HEAP_PROPERTIES heap_properties{};
  heap_properties.Type = D3D12_HEAP_TYPE_READBACK;
  if (FAILED(device->NativeDevice()->CreateCommittedResource(
          &heap_properties, D3D12_HEAP_FLAG_NONE, &resource_desc,
          D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
          IID_PPV_ARGS(&readback_)))) {
    query_heap_.Reset();
    return;
  }
  UINT64 frequency = 0;
  if (device->NativeGraphicsQueue() &&
      SUCCEEDED(device->NativeGraphicsQueue()->GetTimestampFrequency(
          &frequency)) &&
      frequency != 0) {
    period_nanoseconds_ = 1.0e9 / static_cast<double>(frequency);
  }
}

bool D3D12RHITimestampQueryPool::GetResults(std::vector<uint64_t> *out_ticks,
                                            uint32_t first_query,
                                            uint32_t query_count) {
  if (!out_ticks || first_query >= query_count_) {
    return false;
  }
  if (query_count == 0) {
    query_count = query_count_ - first_query;
  }
  if (query_count > query_count_ - first_query) {
    return false;
  }
  D3D12_RANGE range{static_cast<SIZE_T>(first_query) * sizeof(uint64_t),
                    static_cast<SIZE_T>(first_query + query_count) *
                        sizeof(uint64_t)};
  const uint64_t *mapped = nullptr;
  if (FAILED(readback_->Map(0, &range,
                            reinterpret_cast<void **>(
                                const_cast<uint64_t **>(&mapped))))) {
    return false;
  }
  out_ticks->assign(mapped + first_query, mapped + first_query + query_count);
  D3D12_RANGE written{0, 0};
  readback_->Unmap(0, &written);
  return true;
}

std::unique_ptr<IRHITimestampQueryPool>
D3D12RHIDevice::CreateTimestampQueryPool(uint32_t query_count) {
  auto result =
      std::make_unique<D3D12RHITimestampQueryPool>(this, query_count);
  return result->IsValid() ? std::move(result) : nullptr;
}

bool D3D12RHICommandBuffer::WriteTimestamp(IRHITimestampQueryPool *query_pool,
                                            uint32_t query_index) {
  auto *native = AsD3D12<D3D12RHITimestampQueryPool>(query_pool);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      query_index >= native->GetQueryCount()) {
    return false;
  }
  list_->EndQuery(native->NativeHeap(), D3D12_QUERY_TYPE_TIMESTAMP,
                  query_index);
  return true;
}

bool D3D12RHICommandBuffer::ResolveTimestampQueries(
    IRHITimestampQueryPool *query_pool, uint32_t first_query,
    uint32_t query_count) {
  auto *native = AsD3D12<D3D12RHITimestampQueryPool>(query_pool);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      first_query >= native->GetQueryCount()) {
    return false;
  }
  const uint32_t resolved_count =
      query_count == 0 ? native->GetQueryCount() - first_query : query_count;
  if (resolved_count == 0 ||
      resolved_count > native->GetQueryCount() - first_query) {
    return false;
  }
  list_->ResolveQueryData(native->NativeHeap(), D3D12_QUERY_TYPE_TIMESTAMP,
                          first_query, resolved_count,
                          native->ReadbackResource(),
                          static_cast<UINT64>(first_query) * sizeof(uint64_t));
  return true;
}

class D3D12RHIBuffer final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIBuffer,
                              IRHIBuffer> {
public:
  D3D12RHIBuffer(D3D12RHIDevice *device, const RHIBufferDesc &desc)
      : device_(device), size_(desc.size), usage_(desc.usage),
        memory_class_(desc.memory_class), structure_stride_(desc.structure_stride) {
    if (!device_ || size_ == 0) {
      return;
    }
    D3D12_RESOURCE_DESC resource_desc{};
    resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource_desc.Width = HasFlag(usage_, RHIBufferUsage::Uniform)
                              ? static_cast<UINT64>((size_ + 255u) & ~255u)
                              : static_cast<UINT64>(size_);
    resource_desc.Height = 1;
    resource_desc.DepthOrArraySize = 1;
    resource_desc.MipLevels = 1;
    resource_desc.SampleDesc.Count = 1;
    resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (HasFlag(usage_, RHIBufferUsage::Storage) &&
        memory_class_ == RHIMemoryClass::GpuOnly) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }

    D3D12MA::ALLOCATION_DESC allocation_desc{};
    switch (memory_class_) {
    case RHIMemoryClass::CpuToGpu:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
      native_state_ = D3D12_RESOURCE_STATE_GENERIC_READ;
      break;
    case RHIMemoryClass::GpuToCpu:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_READBACK;
      native_state_ = D3D12_RESOURCE_STATE_COPY_DEST;
      break;
    case RHIMemoryClass::GpuOnly:
    default:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
      // DirectX 12 buffers on default heaps are created in COMMON. Explicit
      // RHI barriers move them to UAV/read/copy states when first consumed.
      native_state_ = D3D12_RESOURCE_STATE_COMMON;
      break;
    }
    if (!device_->CreateAllocatedResource(
            allocation_desc, resource_desc, native_state_, &allocation_,
            resource_.ReleaseAndGetAddressOf())) {
      return;
    }
    if (!desc.debug_name.empty()) {
      resource_->SetName(ToWide(desc.debug_name).c_str());
      allocation_->SetName(ToWide(desc.debug_name).c_str());
    }
    if (desc.initial_data) {
      const size_t bytes =
          desc.initial_data_size == 0 ? size_ : desc.initial_data_size;
      if (!UpdateData(desc.initial_data, bytes, 0)) {
        resource_.Reset();
        allocation_->Release();
        allocation_ = nullptr;
      }
    }
  }

  ~D3D12RHIBuffer() override {
    resource_.Reset();
    if (allocation_) {
      allocation_->Release();
    }
  }

  size_t GetSize() const override { return size_; }
  bool UpdateData(const void *data, size_t size, size_t offset) override;
  bool ReadData(void *out_data, size_t size, size_t offset) const override;
  bool IsValid() const override { return resource_ && allocation_; }

  ID3D12Resource *NativeResource() const { return resource_.Get(); }
  D3D12_GPU_VIRTUAL_ADDRESS GPUAddress() const {
    return resource_ ? resource_->GetGPUVirtualAddress() : 0;
  }
  uint32_t StructureStride() const { return structure_stride_; }
  RHIBufferUsage Usage() const { return usage_; }
  D3D12_RESOURCE_STATES NativeState() const { return native_state_; }
  void SetNativeState(D3D12_RESOURCE_STATES state) const {
    native_state_ = state;
  }

private:
  D3D12RHIDevice *device_ = nullptr;
  size_t size_ = 0;
  RHIBufferUsage usage_ = RHIBufferUsage::Storage;
  RHIMemoryClass memory_class_ = RHIMemoryClass::GpuOnly;
  uint32_t structure_stride_ = 0;
  D3D12MA::Allocation *allocation_ = nullptr;
  ComPtr<ID3D12Resource> resource_;
  mutable D3D12_RESOURCE_STATES native_state_ = D3D12_RESOURCE_STATE_COMMON;
};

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
                           TemporaryResource *out) {
  if (!device || !out || size == 0) {
    return false;
  }
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = static_cast<UINT64>(size);
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12MA::ALLOCATION_DESC allocation_desc{};
  allocation_desc.HeapType = heap_type;
  return device->CreateAllocatedResource(
      allocation_desc, resource_desc, initial_state, &out->allocation,
      out->resource.ReleaseAndGetAddressOf());
}

bool D3D12RHIBuffer::UpdateData(const void *data, size_t size, size_t offset) {
  if (!IsValid() || !data || size == 0 || offset > size_ ||
      size > size_ - offset) {
    return false;
  }
  if (memory_class_ == RHIMemoryClass::CpuToGpu) {
    void *mapped = nullptr;
    D3D12_RANGE read_range{0, 0};
    if (FAILED(resource_->Map(0, &read_range, &mapped))) {
      return false;
    }
    std::memcpy(static_cast<uint8_t *>(mapped) + offset, data, size);
    D3D12_RANGE written{offset, offset + size};
    resource_->Unmap(0, &written);
    return true;
  }

  TemporaryResource upload;
  if (!CreateTemporaryBuffer(device_, size, D3D12_HEAP_TYPE_UPLOAD,
                             D3D12_RESOURCE_STATE_GENERIC_READ, &upload)) {
    return false;
  }
  void *mapped = nullptr;
  D3D12_RANGE read_range{0, 0};
  if (FAILED(upload.resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  std::memcpy(mapped, data, size);
  D3D12_RANGE written{0, size};
  upload.resource->Unmap(0, &written);

  const D3D12_RESOURCE_STATES before = native_state_;
  const bool result = device_->ExecuteImmediate(
      [&](ID3D12GraphicsCommandList *list) {
        if (before != D3D12_RESOURCE_STATE_COPY_DEST) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = before;
          barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        list->CopyBufferRegion(resource_.Get(), offset, upload.resource.Get(), 0,
                               size);
        if (before != D3D12_RESOURCE_STATE_COPY_DEST) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
          barrier.Transition.StateAfter = before;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        return true;
      });
  return result;
}

bool D3D12RHIBuffer::ReadData(void *out_data, size_t size,
                              size_t offset) const {
  if (!IsValid() || !out_data || size == 0 || offset > size_ ||
      size > size_ - offset) {
    return false;
  }
  if (memory_class_ != RHIMemoryClass::GpuOnly) {
    void *mapped = nullptr;
    D3D12_RANGE read_range{offset, offset + size};
    if (FAILED(resource_->Map(0, &read_range, &mapped))) {
      return false;
    }
    std::memcpy(out_data, static_cast<const uint8_t *>(mapped) + offset, size);
    D3D12_RANGE written{0, 0};
    resource_->Unmap(0, &written);
    return true;
  }

  TemporaryResource readback;
  if (!CreateTemporaryBuffer(device_, size, D3D12_HEAP_TYPE_READBACK,
                             D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
    return false;
  }
  const D3D12_RESOURCE_STATES before = native_state_;
  if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = before;
          barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        list->CopyBufferRegion(readback.resource.Get(), 0, resource_.Get(),
                               offset, size);
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.StateAfter = before;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        return true;
      })) {
    return false;
  }
  void *mapped = nullptr;
  D3D12_RANGE read_range{0, size};
  if (FAILED(readback.resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  std::memcpy(out_data, mapped, size);
  D3D12_RANGE written{0, 0};
  readback.resource->Unmap(0, &written);
  return true;
}

class D3D12RHITexture final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHITexture,
                              IRHITexture> {
public:
  D3D12RHITexture(D3D12RHIDevice *device, const RHITextureDataDesc &desc)
      : device_(device), width_(desc.width), height_(desc.height),
        layers_(std::max(1u, desc.layers)),
        mip_levels_(std::max(1u, desc.mip_levels)), format_(desc.format),
        usage_(desc.usage), cube_compatible_(desc.cube_compatible) {
    if (!device_ || width_ == 0 || height_ == 0 ||
        ToDXGIFormat(format_) == DXGI_FORMAT_UNKNOWN) {
      return;
    }
    states_.assign(static_cast<size_t>(layers_) * mip_levels_,
                   RHITextureState::Undefined);
    initialized_.assign(static_cast<size_t>(layers_) * mip_levels_, false);

    D3D12_RESOURCE_DESC resource_desc{};
    resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resource_desc.Width = width_;
    resource_desc.Height = height_;
    resource_desc.DepthOrArraySize = static_cast<UINT16>(layers_);
    resource_desc.MipLevels = static_cast<UINT16>(mip_levels_);
    resource_desc.Format = format_ == RHIFormat::D32_SFLOAT
                               ? DXGI_FORMAT_R32_TYPELESS
                               : ToDXGIFormat(format_);
    resource_desc.SampleDesc.Count = 1;
    resource_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    if (HasFlag(usage_, RHITextureUsage::ColorAttachment)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    }
    if (HasFlag(usage_, RHITextureUsage::DepthAttachment)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    }
    if (HasFlag(usage_, RHITextureUsage::Storage)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }

    D3D12MA::ALLOCATION_DESC allocation_desc{};
    allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE optimized_clear{};
    const D3D12_CLEAR_VALUE *optimized_clear_ptr = nullptr;
    if (desc.optimized_clear_value) {
      if (HasFlag(usage_, RHITextureUsage::DepthAttachment)) {
        optimized_clear.Format = DXGI_FORMAT_D32_FLOAT;
        optimized_clear.DepthStencil.Depth =
            desc.optimized_clear_value->depth;
        optimized_clear.DepthStencil.Stencil = static_cast<UINT8>(
            std::min(desc.optimized_clear_value->stencil, 255u));
        optimized_clear_ptr = &optimized_clear;
      } else if (HasFlag(usage_, RHITextureUsage::ColorAttachment)) {
        optimized_clear.Format = ToDXGIFormat(format_);
        std::copy(desc.optimized_clear_value->color.begin(),
                  desc.optimized_clear_value->color.end(),
                  optimized_clear.Color);
        optimized_clear_ptr = &optimized_clear;
      }
    }
    if (!device_->CreateAllocatedResource(
            allocation_desc, resource_desc, D3D12_RESOURCE_STATE_COMMON,
            &allocation_, resource_.ReleaseAndGetAddressOf(),
            optimized_clear_ptr)) {
      return;
    }

    if (!CreateViews()) {
      resource_.Reset();
      allocation_->Release();
      allocation_ = nullptr;
      return;
    }
    if (!desc.subresources.empty() && !Upload(desc.subresources)) {
      resource_.Reset();
      allocation_->Release();
      allocation_ = nullptr;
    }
  }

  ~D3D12RHITexture() override {
    resource_.Reset();
    if (allocation_) {
      allocation_->Release();
    }
  }

  uint32_t GetWidth() const override { return width_; }
  uint32_t GetHeight() const override { return height_; }
  RHIFormat GetFormat() const override { return format_; }
  bool IsValid() const override { return resource_ && allocation_; }
  uint32_t GetLayerCount() const override { return layers_; }
  uint32_t GetMipLevels() const override { return mip_levels_; }
  RHITextureState GetState(uint32_t layer, uint32_t mip_level) const override {
    const size_t index = SubresourceIndex(layer, mip_level);
    return index < states_.size() ? states_[index]
                                  : RHITextureState::Undefined;
  }
  void SetState(RHITextureState state, uint32_t layer,
                uint32_t mip_level) override {
    const size_t index = SubresourceIndex(layer, mip_level);
    if (index < states_.size()) {
      states_[index] = state;
    }
  }
  bool ReadData(void *out_data, size_t data_size, size_t row_bytes,
                uint32_t layer, uint32_t mip_level) const override;

  ID3D12Resource *NativeResource() const { return resource_.Get(); }
  uint32_t NativeSubresource(uint32_t layer, uint32_t mip) const {
    return mip + layer * mip_levels_;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE RTV(uint32_t layer = 0,
                                  uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < rtvs_.size() ? rtvs_[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  D3D12_CPU_DESCRIPTOR_HANDLE DSV(uint32_t layer = 0,
                                  uint32_t mip = 0, bool read_only = false) const {
    const size_t index = SubresourceIndex(layer, mip);
    const auto &views = read_only ? read_only_dsvs_ : dsvs_;
    return index < views.size() ? views[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  D3D12_CPU_DESCRIPTOR_HANDLE SRV() const { return srv_.cpu; }
  D3D12_CPU_DESCRIPTOR_HANDLE UAV(uint32_t layer = 0,
                                  uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < uavs_.size() ? uavs_[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  bool HasSRV() const { return static_cast<bool>(srv_); }
  bool IsInitialized(uint32_t layer = 0, uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < initialized_.size() && initialized_[index];
  }
  void MarkInitialized(uint32_t layer = 0, uint32_t mip = 0) {
    const size_t index = SubresourceIndex(layer, mip);
    if (index < initialized_.size()) {
      initialized_[index] = true;
    }
  }

private:
  size_t SubresourceIndex(uint32_t layer, uint32_t mip) const {
    if (layer >= layers_ || mip >= mip_levels_) {
      return states_.size();
    }
    return static_cast<size_t>(layer) * mip_levels_ + mip;
  }
  bool CreateViews();
  bool Upload(const std::vector<RHITextureSubresourceData> &subresources);

  D3D12RHIDevice *device_ = nullptr;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t layers_ = 1;
  uint32_t mip_levels_ = 1;
  RHIFormat format_ = RHIFormat::Undefined;
  RHITextureUsage usage_ = RHITextureUsage::Sampled;
  bool cube_compatible_ = false;
  D3D12MA::Allocation *allocation_ = nullptr;
  ComPtr<ID3D12Resource> resource_;
  std::vector<RHITextureState> states_;
  std::vector<bool> initialized_;
  std::vector<DescriptorAllocation> rtvs_;
  std::vector<DescriptorAllocation> dsvs_;
  std::vector<DescriptorAllocation> read_only_dsvs_;
  std::vector<DescriptorAllocation> uavs_;
  DescriptorAllocation srv_;
};

bool D3D12RHITexture::CreateViews() {
  ID3D12Device *device = device_->NativeDevice();
  const size_t subresource_count =
      static_cast<size_t>(layers_) * mip_levels_;
  if (HasFlag(usage_, RHITextureUsage::ColorAttachment)) {
    rtvs_.resize(subresource_count);
    for (uint32_t layer = 0; layer < layers_; ++layer) {
      for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
        DescriptorAllocation allocation = device_->RTVArena().Allocate();
        if (!allocation) {
          return false;
        }
        D3D12_RENDER_TARGET_VIEW_DESC view{};
        view.Format = ToDXGIFormat(format_);
        if (layers_ > 1) {
          view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
          view.Texture2DArray.MipSlice = mip;
          view.Texture2DArray.FirstArraySlice = layer;
          view.Texture2DArray.ArraySize = 1;
        } else {
          view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
          view.Texture2D.MipSlice = mip;
        }
        device->CreateRenderTargetView(resource_.Get(), &view, allocation.cpu);
        rtvs_[SubresourceIndex(layer, mip)] = allocation;
      }
    }
  }
  if (HasFlag(usage_, RHITextureUsage::DepthAttachment)) {
    dsvs_.resize(subresource_count);
    read_only_dsvs_.resize(subresource_count);
    for (uint32_t layer = 0; layer < layers_; ++layer) {
      for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
        DescriptorAllocation allocation = device_->DSVArena().Allocate();
        if (!allocation) {
          return false;
        }
        D3D12_DEPTH_STENCIL_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_D32_FLOAT;
        if (layers_ > 1) {
          view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
          view.Texture2DArray.MipSlice = mip;
          view.Texture2DArray.FirstArraySlice = layer;
          view.Texture2DArray.ArraySize = 1;
        } else {
          view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
          view.Texture2D.MipSlice = mip;
        }
        device->CreateDepthStencilView(resource_.Get(), &view, allocation.cpu);
        dsvs_[SubresourceIndex(layer, mip)] = allocation;
        auto read_only = device_->DSVArena().Allocate();
        if (!read_only) return false;
        view.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        device->CreateDepthStencilView(resource_.Get(), &view, read_only.cpu);
        read_only_dsvs_[SubresourceIndex(layer, mip)] = read_only;
      }
    }
  }
  if (HasFlag(usage_, RHITextureUsage::Sampled)) {
    srv_ = device_->ResourceViewArena().Allocate();
    if (!srv_) {
      return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = format_ == RHIFormat::D32_SFLOAT
                      ? DXGI_FORMAT_R32_FLOAT
                      : ToDXGIFormat(format_);
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (cube_compatible_ && layers_ == 6) {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
      view.TextureCube.MipLevels = mip_levels_;
    } else if (layers_ > 1) {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
      view.Texture2DArray.MipLevels = mip_levels_;
      view.Texture2DArray.ArraySize = layers_;
    } else {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
      view.Texture2D.MipLevels = mip_levels_;
    }
    device->CreateShaderResourceView(resource_.Get(), &view, srv_.cpu);
  }
  if (HasFlag(usage_, RHITextureUsage::Storage)) {
    uavs_.resize(subresource_count);
    for (uint32_t layer = 0; layer < layers_; ++layer) {
      for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
        DescriptorAllocation allocation =
            device_->ResourceViewArena().Allocate();
        if (!allocation) {
          return false;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = ToDXGIFormat(format_);
        if (layers_ > 1) {
          view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
          view.Texture2DArray.MipSlice = mip;
          view.Texture2DArray.FirstArraySlice = layer;
          view.Texture2DArray.ArraySize = 1;
        } else {
          view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
          view.Texture2D.MipSlice = mip;
        }
        device->CreateUnorderedAccessView(resource_.Get(), nullptr, &view,
                                          allocation.cpu);
        uavs_[SubresourceIndex(layer, mip)] = allocation;
      }
    }
  }
  return true;
}

bool D3D12RHITexture::Upload(
    const std::vector<RHITextureSubresourceData> &subresources) {
  const D3D12_RESOURCE_DESC resource_desc = resource_->GetDesc();
  std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(
      subresources.size());
  std::vector<UINT> row_counts(subresources.size());
  std::vector<UINT64> row_sizes(subresources.size());
  UINT64 total_size = 0;
  std::vector<uint32_t> native_indices;
  native_indices.reserve(subresources.size());
  for (const auto &source : subresources) {
    if (!source.data || source.array_layer >= layers_ ||
        source.mip_level >= mip_levels_) {
      return false;
    }
    native_indices.push_back(
        NativeSubresource(source.array_layer, source.mip_level));
  }

  UINT64 cursor = 0;
  for (size_t i = 0; i < subresources.size(); ++i) {
    UINT64 required = 0;
    device_->NativeDevice()->GetCopyableFootprints(
        &resource_desc, native_indices[i], 1, cursor, &footprints[i],
        &row_counts[i], &row_sizes[i], &required);
    cursor = footprints[i].Offset + required;
  }
  total_size = cursor;
  TemporaryResource upload;
  if (!CreateTemporaryBuffer(device_, static_cast<size_t>(total_size),
                             D3D12_HEAP_TYPE_UPLOAD,
                             D3D12_RESOURCE_STATE_GENERIC_READ, &upload)) {
    return false;
  }
  uint8_t *mapped = nullptr;
  D3D12_RANGE read_range{0, 0};
  if (FAILED(upload.resource->Map(0, &read_range,
                                  reinterpret_cast<void **>(&mapped)))) {
    return false;
  }
  for (size_t i = 0; i < subresources.size(); ++i) {
    const auto &source = subresources[i];
    const uint32_t width = source.width != 0
                               ? source.width
                               : std::max(1u, width_ >> source.mip_level);
    const uint32_t height = source.height != 0
                                ? source.height
                                : std::max(1u, height_ >> source.mip_level);
    const size_t tight_row_bytes =
        IsBlockCompressed(format_)
            ? static_cast<size_t>((width + 3u) / 4u) *
                  FormatBytesPerBlock(format_)
            : static_cast<size_t>(width) * FormatBytesPerBlock(format_);
    const uint32_t rows =
        IsBlockCompressed(format_) ? (height + 3u) / 4u : height;
    if (source.data_size != 0 &&
        source.data_size < tight_row_bytes * rows) {
      upload.resource->Unmap(0, nullptr);
      return false;
    }
    auto *destination = mapped + footprints[i].Offset;
    const auto *source_bytes = static_cast<const uint8_t *>(source.data);
    for (uint32_t row = 0; row < rows; ++row) {
      std::memcpy(destination +
                      static_cast<size_t>(row) * footprints[i].Footprint.RowPitch,
                  source_bytes + static_cast<size_t>(row) * tight_row_bytes,
                  tight_row_bytes);
    }
  }
  upload.resource->Unmap(0, nullptr);

  if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
        D3D12_RESOURCE_BARRIER to_copy{};
        to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_copy.Transition.pResource = resource_.Get();
        to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
        to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1, &to_copy);
        for (size_t i = 0; i < subresources.size(); ++i) {
          D3D12_TEXTURE_COPY_LOCATION destination{};
          destination.pResource = resource_.Get();
          destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
          destination.SubresourceIndex = native_indices[i];
          D3D12_TEXTURE_COPY_LOCATION source{};
          source.pResource = upload.resource.Get();
          source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
          source.PlacedFootprint = footprints[i];
          list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        }
        D3D12_RESOURCE_BARRIER to_read = to_copy;
        to_read.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        to_read.Transition.StateAfter =
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        list->ResourceBarrier(1, &to_read);
        return true;
      })) {
    return false;
  }
  std::fill(states_.begin(), states_.end(), RHITextureState::ShaderRead);
  for (const auto &source : subresources) {
    MarkInitialized(source.array_layer, source.mip_level);
  }
  return true;
}

bool D3D12RHITexture::ReadData(void *out_data, size_t data_size,
                               size_t row_bytes, uint32_t layer,
                               uint32_t mip_level) const {
  if (!IsValid() || !out_data ||
      !HasFlag(usage_, RHITextureUsage::TransferSrc) || layer >= layers_ ||
      mip_level >= mip_levels_) {
    return false;
  }
  const uint32_t width = std::max(1u, width_ >> mip_level);
  const uint32_t height = std::max(1u, height_ >> mip_level);
  const size_t tight_row_bytes =
      IsBlockCompressed(format_)
          ? static_cast<size_t>((width + 3u) / 4u) *
                FormatBytesPerBlock(format_)
          : static_cast<size_t>(width) * FormatBytesPerBlock(format_);
  const uint32_t rows =
      IsBlockCompressed(format_) ? (height + 3u) / 4u : height;
  const size_t destination_row_bytes =
      row_bytes == 0 ? tight_row_bytes : row_bytes;
  if (destination_row_bytes < tight_row_bytes ||
      data_size < destination_row_bytes * rows) {
    return false;
  }

  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT row_count = 0;
  UINT64 row_size = 0;
  UINT64 total_size = 0;
  const D3D12_RESOURCE_DESC resource_desc = resource_->GetDesc();
  const uint32_t subresource = NativeSubresource(layer, mip_level);
  device_->NativeDevice()->GetCopyableFootprints(
      &resource_desc, subresource, 1, 0, &footprint, &row_count, &row_size,
      &total_size);
  TemporaryResource readback;
  if (!CreateTemporaryBuffer(device_, static_cast<size_t>(total_size),
                             D3D12_HEAP_TYPE_READBACK,
                             D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
    return false;
  }
  const RHITextureState logical_state = GetState(layer, mip_level);
  const D3D12_RESOURCE_STATES before = ToD3D12TextureState(logical_state);
  if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = before;
          barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.Subresource = subresource;
          list->ResourceBarrier(1, &barrier);
        }
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readback.resource.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = resource_.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = subresource;
        list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.StateAfter = before;
          barrier.Transition.Subresource = subresource;
          list->ResourceBarrier(1, &barrier);
        }
        return true;
      })) {
    return false;
  }
  const uint8_t *mapped = nullptr;
  D3D12_RANGE read_range{0, static_cast<SIZE_T>(total_size)};
  if (FAILED(readback.resource->Map(
          0, &read_range,
          reinterpret_cast<void **>(const_cast<uint8_t **>(&mapped))))) {
    return false;
  }
  auto *destination = static_cast<uint8_t *>(out_data);
  for (uint32_t row = 0; row < rows; ++row) {
    std::memcpy(destination + static_cast<size_t>(row) * destination_row_bytes,
                mapped + footprint.Offset +
                    static_cast<size_t>(row) * footprint.Footprint.RowPitch,
                tight_row_bytes);
  }
  D3D12_RANGE written{0, 0};
  readback.resource->Unmap(0, &written);
  return true;
}

class D3D12RHISwapchain final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHISwapchain,
                              IRHISwapchain> {
public:
  ~D3D12RHISwapchain() override {
    if (device_ && swapchain_) {
      device_->WaitIdle();
    }
    ReleaseBuffers();
    if (uses_direct_composition_ && composition_device_) {
      if (composition_visual_) {
        composition_visual_->SetContent(nullptr);
      }
      if (composition_target_) {
        composition_target_->SetRoot(nullptr);
      }
      composition_device_->Commit();
    }
    swapchain_.Reset();
    composition_visual_.Reset();
    composition_target_.Reset();
    composition_device_.Reset();
  }

  bool Initialize(IRHIDevice *device, const RHINativeSurface &surface,
                  const SwapchainConfig &config) override {
    device_ = AsD3D12<D3D12RHIDevice>(device);
    if (!device_ || !device_->NativeFactory() ||
        surface.type != RHINativeSurfaceType::GLFW || !surface.handle) {
      return false;
    }
    auto *window = static_cast<GLFWwindow *>(surface.handle);
    hwnd_ = glfwGetWin32Window(window);
    if (!hwnd_ || !IsWindow(hwnd_)) {
      LOG_ERROR("D3D12 swapchain requires a valid GLFW Win32 window");
      return false;
    }

    config_ = config;
    config_.width = std::max(1u, config_.width);
    config_.height = std::max(1u, config_.height);
    buffer_count_ = std::clamp(std::max(2u, config_.max_frames_in_flight),
                               2u, static_cast<uint32_t>(
                                       DXGI_MAX_SWAP_CHAIN_BUFFERS));
    BOOL allow_tearing = FALSE;
    if (config_.presentation_policy ==
            PresentationPolicy::UncappedAllowTearing &&
        SUCCEEDED(device_->NativeFactory()->CheckFeatureSupport(
            DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing,
            sizeof(allow_tearing))) &&
        allow_tearing) {
      swapchain_flags_ |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
      allow_tearing_ = true;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = config_.width;
    desc.Height = config_.height;
    desc.Format = native_format_;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = buffer_count_;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    const bool transparent_surface =
        glfwGetWindowAttrib(window, GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE;
    desc.AlphaMode = transparent_surface ? DXGI_ALPHA_MODE_PREMULTIPLIED
                                         : DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = swapchain_flags_;
    ComPtr<IDXGISwapChain1> base_swapchain;
    if (transparent_surface) {
      if (!CheckHR(device_->NativeFactory()->CreateSwapChainForComposition(
                       device_->NativeGraphicsQueue(), &desc, nullptr,
                       &base_swapchain),
                   "transparent composition swapchain creation") ||
          !CheckHR(DCompositionCreateDevice(
                       nullptr, IID_PPV_ARGS(&composition_device_)),
                   "DirectComposition device creation") ||
          !CheckHR(composition_device_->CreateTargetForHwnd(
                       hwnd_, TRUE, &composition_target_),
                   "DirectComposition target creation") ||
          !CheckHR(composition_device_->CreateVisual(&composition_visual_),
                   "DirectComposition visual creation") ||
          !CheckHR(composition_visual_->SetContent(base_swapchain.Get()),
                   "DirectComposition swapchain binding") ||
          !CheckHR(composition_target_->SetRoot(composition_visual_.Get()),
                   "DirectComposition root binding") ||
          !CheckHR(composition_device_->Commit(),
                   "DirectComposition initial commit")) {
        return false;
      }
      SetWindowLongPtrW(
          hwnd_, GWL_EXSTYLE,
          GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_NOREDIRECTIONBITMAP);
      uses_direct_composition_ = true;
      LOG_INFO("D3D12 transparent DirectComposition swapchain enabled");
    } else if (!CheckHR(device_->NativeFactory()->CreateSwapChainForHwnd(
                            device_->NativeGraphicsQueue(), hwnd_, &desc,
                            nullptr, nullptr, &base_swapchain),
                        "swapchain creation")) {
      return false;
    }
    if (
        !CheckHR(base_swapchain.As(&swapchain_),
                 "IDXGISwapChain3 query")) {
      return false;
    }
    if (!uses_direct_composition_) {
      device_->NativeFactory()->MakeWindowAssociation(
          hwnd_, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    }
    buffers_valid_ = CreateBuffers();
    return buffers_valid_;
  }

  bool Recreate(uint32_t new_width, uint32_t new_height) override {
    SwapchainConfig requested = config_;
    requested.width = new_width;
    requested.height = new_height;
    return Reconfigure(requested);
  }

  bool Reconfigure(const SwapchainConfig &requested) override {
    const uint32_t new_width = requested.width;
    const uint32_t new_height = requested.height;
    if (!swapchain_ || !device_ || new_width == 0 || new_height == 0) {
      return false;
    }
    // A transparency-capable Win32 window already owns one premultiplied
    // DirectComposition surface. Active logical transparency does not require
    // replacing that HWND/DComp chain; only extent changes touch buffers.
    if (new_width == config_.width && new_height == config_.height) {
      config_.transparent = requested.transparent;
      config_.allow_present_clipping = requested.allow_present_clipping;
      config_.presentation_policy = requested.presentation_policy;
      return true;
    }
    device_->WaitIdle();
    if (std::any_of(acquired_.begin(), acquired_.end(),
                    [](bool value) { return value; })) {
      LOG_ERROR("Cannot recreate D3D12 swapchain with acquired images");
      return false;
    }
    ReleaseBuffers();
    buffers_valid_ = false;
    const HRESULT resize_result = swapchain_->ResizeBuffers(
        buffer_count_, new_width, new_height, native_format_,
        swapchain_flags_);
    if (!CheckHR(resize_result, "swapchain resize")) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "swapchain resize", resize_result);
      // ResizeBuffers rejected the transaction. Reacquire the previous
      // buffers when possible and never publish the requested config.
      buffers_valid_ = CreateBuffers();
      return false;
    }
    config_ = requested;
    config_.width = new_width;
    config_.height = new_height;
    buffers_valid_ = CreateBuffers();
    if (!buffers_valid_) {
      // ResizeBuffers already committed the new native extent. This is not a
      // recoverable rejection: make the incomplete object observably invalid
      // so Engine cannot claim that the prior presentation survived.
      ReleaseBuffers();
    }
    return buffers_valid_;
  }

  bool AcquireNextImage(RHIAcquiredImage *out_image) override {
    if (!out_image || !swapchain_) {
      return false;
    }
    const uint32_t index = swapchain_->GetCurrentBackBufferIndex();
    if (index >= backbuffers_.size() || acquired_[index]) {
      LOG_ERROR("D3D12 swapchain image {} is already acquired", index);
      return false;
    }
    acquired_[index] = true;
    out_image->image_index = index;
    out_image->present_token =
        std::make_unique<D3D12RHIPresentToken>(this, index);
    return true;
  }

  bool Present(RHIAcquiredImage &&image) override {
    auto *token = AsD3D12<D3D12RHIPresentToken>(image.present_token.get());
    if (!token || token->Owner() != this ||
        token->ImageIndex() != image.image_index || !token->Submitted() ||
        image.image_index >= acquired_.size() ||
        !acquired_[image.image_index] ||
        states_[image.image_index] != RHITextureState::Present) {
      LOG_ERROR("Cannot present an invalid, unsubmitted, or unready D3D12 image");
      return false;
    }
    const UINT interval =
        config_.presentation_policy == PresentationPolicy::Synchronized
            ? 1u
            : 0u;
    const UINT flags =
        config_.presentation_policy ==
                    PresentationPolicy::UncappedAllowTearing &&
                allow_tearing_
            ? DXGI_PRESENT_ALLOW_TEARING
            : 0u;
    const HRESULT result = swapchain_->Present(interval, flags);
    if (FAILED(result)) {
      CheckHR(result, "swapchain present");
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "swapchain present", result);
      return false;
    }
    acquired_[image.image_index] = false;
    token->Consume();
    image.present_token.reset();
    return true;
  }

  bool IsValid() const override {
    return swapchain_ && buffers_valid_ &&
           backbuffers_.size() == buffer_count_ &&
           rtvs_.size() == buffer_count_ &&
           states_.size() == buffer_count_ &&
           acquired_.size() == buffer_count_ &&
           std::all_of(backbuffers_.begin(), backbuffers_.end(),
                       [](const auto &buffer) { return buffer != nullptr; }) &&
           std::all_of(rtvs_.begin(), rtvs_.end(),
                       [](D3D12_CPU_DESCRIPTOR_HANDLE handle) {
                         return handle.ptr != 0;
                       }) &&
           rtv_arena_.Heap() && depth_resource_ && depth_allocation_ &&
           dsv_arena_.Heap() && static_cast<bool>(dsv_);
  }

  bool CaptureImage(uint32_t image_index,
                    RHISwapchainCapture *out_capture) override {
    if (!device_ || !out_capture || image_index >= backbuffers_.size()) {
      return false;
    }
    const auto resource_desc = backbuffers_[image_index]->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT row_count = 0;
    UINT64 row_size = 0;
    UINT64 total_size = 0;
    device_->NativeDevice()->GetCopyableFootprints(
        &resource_desc, 0, 1, 0, &footprint, &row_count, &row_size,
        &total_size);
    TemporaryResource readback;
    if (!CreateTemporaryBuffer(device_, static_cast<size_t>(total_size),
                               D3D12_HEAP_TYPE_READBACK,
                               D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(states_[image_index]);
    if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
          if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backbuffers_[image_index].Get();
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.Subresource = 0;
            list->ResourceBarrier(1, &barrier);
          }
          D3D12_TEXTURE_COPY_LOCATION destination{};
          destination.pResource = readback.resource.Get();
          destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
          destination.PlacedFootprint = footprint;
          D3D12_TEXTURE_COPY_LOCATION source{};
          source.pResource = backbuffers_[image_index].Get();
          source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
          source.SubresourceIndex = 0;
          list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
          if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backbuffers_[image_index].Get();
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.StateAfter = before;
            barrier.Transition.Subresource = 0;
            list->ResourceBarrier(1, &barrier);
          }
          return true;
        })) {
      return false;
    }
    const uint8_t *mapped = nullptr;
    D3D12_RANGE read_range{0, static_cast<SIZE_T>(total_size)};
    if (FAILED(readback.resource->Map(
            0, &read_range,
            reinterpret_cast<void **>(const_cast<uint8_t **>(&mapped))))) {
      return false;
    }
    out_capture->width = config_.width;
    out_capture->height = config_.height;
    out_capture->rgba8.resize(static_cast<size_t>(config_.width) *
                              config_.height * 4u);
    for (uint32_t y = 0; y < config_.height; ++y) {
      const uint8_t *source_row =
          mapped + footprint.Offset +
          static_cast<size_t>(y) * footprint.Footprint.RowPitch;
      uint8_t *destination_row =
          out_capture->rgba8.data() + static_cast<size_t>(y) * config_.width * 4u;
      for (uint32_t x = 0; x < config_.width; ++x) {
        destination_row[x * 4u + 0u] = source_row[x * 4u + 2u];
        destination_row[x * 4u + 1u] = source_row[x * 4u + 1u];
        destination_row[x * 4u + 2u] = source_row[x * 4u + 0u];
        destination_row[x * 4u + 3u] = source_row[x * 4u + 3u];
      }
    }
    D3D12_RANGE written{0, 0};
    readback.resource->Unmap(0, &written);
    return true;
  }

  uint32_t GetImageCount() const override {
    return static_cast<uint32_t>(backbuffers_.size());
  }
  uint32_t GetWidth() const override { return config_.width; }
  uint32_t GetHeight() const override { return config_.height; }
  RHIFormat GetColorFormat() const override {
    return RHIFormat::B8G8R8A8_SRGB;
  }

  ID3D12Resource *Backbuffer(uint32_t index) const {
    return index < backbuffers_.size() ? backbuffers_[index].Get() : nullptr;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE RTV(uint32_t index) const {
    return index < rtvs_.size() ? rtvs_[index]
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  RHITextureState State(uint32_t index) const {
    return index < states_.size() ? states_[index] : RHITextureState::Undefined;
  }
  void SetState(uint32_t index, RHITextureState state) {
    if (index < states_.size()) {
      states_[index] = state;
    }
  }
  ID3D12Resource *DepthResource() const { return depth_resource_.Get(); }
  D3D12_CPU_DESCRIPTOR_HANDLE DSV() const { return dsv_.cpu; }
  RHITextureState DepthState() const { return depth_state_; }
  void SetDepthState(RHITextureState state) { depth_state_ = state; }
  void Abandon(uint32_t image_index) {
    if (image_index < acquired_.size()) {
      acquired_[image_index] = false;
    }
  }

private:
  bool CreateBuffers() {
    buffers_valid_ = false;
    backbuffers_.resize(buffer_count_);
    rtvs_.resize(buffer_count_);
    states_.assign(buffer_count_, RHITextureState::Present);
    acquired_.assign(buffer_count_, false);
    if (!rtv_arena_.Initialize(device_->NativeDevice(),
                               D3D12_DESCRIPTOR_HEAP_TYPE_RTV, buffer_count_,
                               false)) {
      return false;
    }
    for (uint32_t index = 0; index < buffer_count_; ++index) {
      if (!CheckHR(swapchain_->GetBuffer(
                       index, IID_PPV_ARGS(&backbuffers_[index])),
                   "swapchain buffer query")) {
        return false;
      }
      const DescriptorAllocation rtv = rtv_arena_.Allocate();
      if (!rtv) {
        return false;
      }
      // Flip-model swapchains require a non-sRGB resource format, but the RTV
      // may use the compatible sRGB view. The renderer writes canonical linear
      // color, so this view performs the same presentation encoding as the
      // Vulkan sRGB swapchain and Metal drawable path.
      D3D12_RENDER_TARGET_VIEW_DESC view{};
      view.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
      view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
      view.Texture2D.MipSlice = 0;
      view.Texture2D.PlaneSlice = 0;
      device_->NativeDevice()->CreateRenderTargetView(
          backbuffers_[index].Get(), &view, rtv.cpu);
      rtvs_[index] = rtv.cpu;
    }

    D3D12_RESOURCE_DESC depth_desc{};
    depth_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth_desc.Width = config_.width;
    depth_desc.Height = config_.height;
    depth_desc.DepthOrArraySize = 1;
    depth_desc.MipLevels = 1;
    depth_desc.Format = DXGI_FORMAT_D32_FLOAT;
    depth_desc.SampleDesc.Count = 1;
    depth_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depth_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12MA::ALLOCATION_DESC allocation_desc{};
    allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE optimized_clear{};
    optimized_clear.Format = DXGI_FORMAT_D32_FLOAT;
    optimized_clear.DepthStencil.Depth = 1.0f;
    if (!device_->CreateAllocatedResource(
            allocation_desc, depth_desc, D3D12_RESOURCE_STATE_DEPTH_WRITE,
            &depth_allocation_, depth_resource_.ReleaseAndGetAddressOf(),
            &optimized_clear) ||
        !dsv_arena_.Initialize(device_->NativeDevice(),
                               D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false)) {
      return false;
    }
    dsv_ = dsv_arena_.Allocate();
    if (!dsv_) {
      return false;
    }
    device_->NativeDevice()->CreateDepthStencilView(depth_resource_.Get(),
                                                     nullptr, dsv_.cpu);
    depth_state_ = RHITextureState::DepthWrite;
    buffers_valid_ = true;
    return true;
  }

  void ReleaseBuffers() {
    backbuffers_.clear();
    rtvs_.clear();
    states_.clear();
    acquired_.clear();
    depth_resource_.Reset();
    if (depth_allocation_) {
      depth_allocation_->Release();
      depth_allocation_ = nullptr;
    }
    dsv_ = {};
  }

  D3D12RHIDevice *device_ = nullptr;
  HWND hwnd_ = nullptr;
  SwapchainConfig config_{};
  uint32_t buffer_count_ = 0;
  UINT swapchain_flags_ = 0;
  bool allow_tearing_ = false;
  bool uses_direct_composition_ = false;
  bool buffers_valid_ = false;
  const DXGI_FORMAT native_format_ = DXGI_FORMAT_B8G8R8A8_UNORM;
  ComPtr<IDXGISwapChain3> swapchain_;
  ComPtr<IDCompositionDevice> composition_device_;
  ComPtr<IDCompositionTarget> composition_target_;
  ComPtr<IDCompositionVisual> composition_visual_;
  std::vector<ComPtr<ID3D12Resource>> backbuffers_;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs_;
  std::vector<RHITextureState> states_;
  std::vector<bool> acquired_;
  DescriptorArena rtv_arena_;
  D3D12MA::Allocation *depth_allocation_ = nullptr;
  ComPtr<ID3D12Resource> depth_resource_;
  DescriptorArena dsv_arena_;
  DescriptorAllocation dsv_;
  RHITextureState depth_state_ = RHITextureState::Undefined;
};

D3D12RHIPresentToken::~D3D12RHIPresentToken() {
  if (owner_) {
    owner_->Abandon(image_index_);
  }
}

bool D3D12RHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index, const float *clear_color,
    bool use_depth_attachment, RHIRenderingContents contents) {
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginSwapchainRendering(
      swapchain, image_index, color_ops, use_depth_attachment,
      RHIAttachmentOps::ClearDepthStore(1.0f), contents);
}

bool D3D12RHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index,
    const RHIAttachmentOps &color_ops, bool use_depth_attachment,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *native = AsD3D12<D3D12RHISwapchain>(swapchain);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !native || !native->IsValid() ||
      image_index >= native->GetImageCount() ||
      native->State(image_index) != RHITextureState::ColorAttachment) {
    return false;
  }
  active_color_textures_.clear();
  active_depth_texture_ = nullptr;
  active_swapchain_ = native;
  active_swapchain_image_ = image_index;
  active_swapchain_rtv_ = native->RTV(image_index);
  active_rendering_contents_ = contents;
  discard_swapchain_color_on_end_ =
      color_ops.store_op == RHIAttachmentStoreOp::DontCare;
  discard_swapchain_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;

  const bool bind_depth = use_depth_attachment && swapchain_depth_enabled_;
  D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
  if (bind_depth) {
    if (!native->DepthResource() || native->DSV().ptr == 0) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(native->DepthState());
    if (before != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
      D3D12_RESOURCE_BARRIER barrier{};
      barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barrier.Transition.pResource = native->DepthResource();
      barrier.Transition.StateBefore = before;
      barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
      barrier.Transition.Subresource = 0;
      list_->ResourceBarrier(1, &barrier);
      native->SetDepthState(RHITextureState::DepthWrite);
    }
    dsv = native->DSV();
  }
  list_->OMSetRenderTargets(1, &active_swapchain_rtv_, FALSE,
                            bind_depth ? &dsv : nullptr);
  if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
    list_->ClearRenderTargetView(active_swapchain_rtv_,
                                 color_ops.clear_value.color.data(), 0,
                                 nullptr);
  } else if (color_ops.load_op == RHIAttachmentLoadOp::DontCare) {
    list_->DiscardResource(native->Backbuffer(image_index), nullptr);
  }
  if (bind_depth) {
    if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearDepthStencilView(
          dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
          static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
    } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare) {
      list_->DiscardResource(native->DepthResource(), nullptr);
    }
  } else {
    discard_swapchain_depth_on_end_ = false;
  }
  return true;
}

bool D3D12RHICommandBuffer::EndSwapchainRendering(IRHISwapchain *swapchain,
                                                   uint32_t image_index) {
  auto *native = AsD3D12<D3D12RHISwapchain>(swapchain);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      native != active_swapchain_ ||
      image_index != active_swapchain_image_) {
    return false;
  }
  if (discard_swapchain_color_on_end_) {
    list_->DiscardResource(native->Backbuffer(image_index), nullptr);
  }
  if (discard_swapchain_depth_on_end_) {
    list_->DiscardResource(native->DepthResource(), nullptr);
  }
  active_swapchain_ = nullptr;
  active_swapchain_rtv_ = {};
  discard_swapchain_color_on_end_ = false;
  discard_swapchain_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}

bool D3D12RHICommandBuffer::ExecuteSecondaryCommandBuffers(
    const std::vector<IRHICommandBuffer *> &command_buffers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      active_rendering_contents_ !=
          RHIRenderingContents::SecondaryCommandBuffers ||
      command_buffers.empty()) {
    return false;
  }
  for (IRHICommandBuffer *command_buffer : command_buffers) {
    auto *secondary = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
    if (!secondary || secondary->device_ != device_ ||
        secondary->GetLevel() != RHICommandBufferLevel::Secondary ||
        !secondary->IsClosed()) {
      return false;
    }
  }
  for (IRHICommandBuffer *command_buffer : command_buffers) {
    auto *secondary = static_cast<D3D12RHICommandBuffer *>(command_buffer);
    if (secondary->has_bundle_viewport_) {
      list_->RSSetViewports(1, &secondary->bundle_viewport_);
    }
    if (secondary->has_bundle_scissor_) {
      list_->RSSetScissorRects(1, &secondary->bundle_scissor_);
    }
    if (secondary->bundle_descriptor_heap_count_ > 0) {
      list_->SetDescriptorHeaps(secondary->bundle_descriptor_heap_count_,
                                secondary->bundle_descriptor_heaps_.data());
    }
    list_->ExecuteBundle(secondary->NativeList());
  }
  return true;
}

void D3D12RHICommandBuffer::SetSwapchainDepthAttachment(
    IRHISwapchain *swapchain, bool enabled) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return;
  }
  if (!swapchain) {
    swapchain_depth_enabled_ = enabled;
    return;
  }
  swapchain_depth_enabled_ =
      AsD3D12<D3D12RHISwapchain>(swapchain) != nullptr && enabled;
}

void RecordTextureTransition(ID3D12GraphicsCommandList *list,
                             D3D12RHITexture *texture, uint32_t layer,
                             uint32_t mip, RHITextureState after) {
  const RHITextureState before = texture->GetState(layer, mip);
  const D3D12_RESOURCE_STATES native_before = ToD3D12TextureState(before);
  const D3D12_RESOURCE_STATES native_after = ToD3D12TextureState(after);
  if (native_before != native_after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture->NativeResource();
    barrier.Transition.StateBefore = native_before;
    barrier.Transition.StateAfter = native_after;
    barrier.Transition.Subresource = texture->NativeSubresource(layer, mip);
    list->ResourceBarrier(1, &barrier);
  } else if (native_after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = texture->NativeResource();
    list->ResourceBarrier(1, &barrier);
  }
  texture->SetState(after, layer, mip);
}

void DiscardTextureSubresource(ID3D12GraphicsCommandList *list,
                               D3D12RHITexture *texture, uint32_t layer = 0,
                               uint32_t mip = 0) {
  D3D12_DISCARD_REGION region{};
  region.FirstSubresource = texture->NativeSubresource(layer, mip);
  region.NumSubresources = 1;
  list->DiscardResource(texture->NativeResource(), &region);
}

bool D3D12RHICommandBuffer::Clear(const float clear_color[4]) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !clear_color ||
      (active_color_textures_.empty() && !active_swapchain_)) {
    return false;
  }
  if (active_swapchain_) {
    list_->ClearRenderTargetView(active_swapchain_rtv_, clear_color, 0,
                                 nullptr);
  }
  for (D3D12RHITexture *texture : active_color_textures_) {
    list_->ClearRenderTargetView(texture->RTV(), clear_color, 0, nullptr);
    texture->MarkInitialized();
  }
  return true;
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const float *clear_color, float clear_depth,
    RHIRenderingContents contents) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginTextureRendering(
      colors, depth_texture, width, height, color_ops,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const RHIAttachmentOps &color_ops,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return BeginTextureRendering(colors, depth_texture, width, height, color_ops,
                               depth_ops, contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const float *clear_color, float clear_depth,
    RHIRenderingContents contents) {
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginTextureRendering(
      color_textures, depth_texture, width, height, color_ops,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      width == 0 || height == 0 ||
      color_textures.size() > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT ||
      (color_textures.empty() && !depth_texture)) {
    return false;
  }
  active_color_textures_.clear();
  discard_texture_colors_on_end_ =
      color_ops.store_op == RHIAttachmentStoreOp::DontCare;
  discard_texture_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;
  active_rendering_contents_ = contents;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
  rtvs.reserve(color_textures.size());
  for (IRHITexture *texture : color_textures) {
    auto *native = AsD3D12<D3D12RHITexture>(texture);
    if (!native || native->RTV().ptr == 0) {
      active_color_textures_.clear();
      return false;
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::ColorAttachment);
    active_color_textures_.push_back(native);
    rtvs.push_back(native->RTV());
  }
  active_depth_texture_ = AsD3D12<D3D12RHITexture>(depth_texture);
  active_depth_layer_ = 0;
  if (depth_texture &&
      (!active_depth_texture_ || active_depth_texture_->DSV().ptr == 0)) {
    active_color_textures_.clear();
    active_depth_texture_ = nullptr;
    return false;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
  if (active_depth_texture_) {
    RecordTextureTransition(list_.Get(), active_depth_texture_, 0, 0,
                            depth_ops.depth_read_only ? RHITextureState::DepthRead : RHITextureState::DepthWrite);
    if (depth_ops.depth_read_only &&
        (depth_ops.load_op != RHIAttachmentLoadOp::Load ||
         depth_ops.store_op != RHIAttachmentStoreOp::Store ||
         !active_depth_texture_->IsInitialized())) return false;
    dsv = active_depth_texture_->DSV(0, 0, depth_ops.depth_read_only);
  }
  list_->OMSetRenderTargets(static_cast<UINT>(rtvs.size()), rtvs.data(), FALSE,
                            active_depth_texture_ ? &dsv : nullptr);

  for (size_t index = 0; index < active_color_textures_.size(); ++index) {
    D3D12RHITexture *texture = active_color_textures_[index];
    if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearRenderTargetView(rtvs[index],
                                   color_ops.clear_value.color.data(), 0,
                                   nullptr);
    } else if (color_ops.load_op == RHIAttachmentLoadOp::DontCare ||
               !texture->IsInitialized()) {
      // Loading a newly allocated render target has no defined contents. A
      // discard establishes D3D12 initialization without inventing pixel data.
      DiscardTextureSubresource(list_.Get(), texture);
    }
    texture->MarkInitialized();
  }
  if (active_depth_texture_) {
    if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearDepthStencilView(
          dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
          static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
    } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare ||
               !active_depth_texture_->IsInitialized()) {
      DiscardTextureSubresource(list_.Get(), active_depth_texture_);
    }
    active_depth_texture_->MarkInitialized();
  } else {
    discard_texture_depth_on_end_ = false;
  }
  return true;
}

bool D3D12RHICommandBuffer::EndTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return EndTextureRendering(colors, depth_texture);
}

bool D3D12RHICommandBuffer::EndTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  for (IRHITexture *texture : color_textures) {
    auto *native = AsD3D12<D3D12RHITexture>(texture);
    if (!native) {
      return false;
    }
    if (discard_texture_colors_on_end_) {
      DiscardTextureSubresource(list_.Get(), native);
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::ShaderRead);
  }
  if (depth_texture) {
    auto *native = AsD3D12<D3D12RHITexture>(depth_texture);
    if (!native) {
      return false;
    }
    if (discard_texture_depth_on_end_) {
      DiscardTextureSubresource(list_.Get(), native);
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::DepthRead);
  }
  active_color_textures_.clear();
  active_depth_texture_ = nullptr;
  discard_texture_colors_on_end_ = false;
  discard_texture_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}

bool D3D12RHICommandBuffer::BeginDepthRendering(IRHITexture *texture,
                                                 uint32_t layer,
                                                 uint32_t width,
                                                 uint32_t height,
                                                 float clear_depth,
                                                 RHIRenderingContents contents) {
  return BeginDepthRendering(
      texture, layer, width, height,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginDepthRendering(
    IRHITexture *texture, uint32_t layer, uint32_t width, uint32_t height,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *native = AsD3D12<D3D12RHITexture>(texture);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      width == 0 || height == 0 ||
      layer >= native->GetLayerCount() || native->DSV(layer).ptr == 0) {
    return false;
  }
  active_color_textures_.clear();
  active_depth_texture_ = native;
  active_depth_layer_ = layer;
  discard_texture_colors_on_end_ = false;
  discard_texture_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;
  active_rendering_contents_ = contents;
  RecordTextureTransition(list_.Get(), native, layer, 0,
                          RHITextureState::DepthWrite);
  D3D12_CPU_DESCRIPTOR_HANDLE dsv = native->DSV(layer);
  list_->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
  if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
    list_->ClearDepthStencilView(
        dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
        static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
  } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare ||
             !native->IsInitialized(layer)) {
    DiscardTextureSubresource(list_.Get(), native, layer);
  }
  native->MarkInitialized(layer);
  return true;
}

bool D3D12RHICommandBuffer::EndDepthRendering(IRHITexture *texture,
                                               uint32_t layer) {
  auto *native = AsD3D12<D3D12RHITexture>(texture);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      layer >= native->GetLayerCount()) {
    return false;
  }
  if (discard_texture_depth_on_end_) {
    DiscardTextureSubresource(list_.Get(), native, layer);
  }
  RecordTextureTransition(list_.Get(), native, layer, 0,
                          RHITextureState::DepthRead);
  active_depth_texture_ = nullptr;
  discard_texture_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}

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
  for (const auto &binding : bindings_) {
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

  std::vector<D3D12_ROOT_PARAMETER1> parameters;
  size_t sampler_parameter_count = 0;
  for (const auto &set_samplers : sampler_ranges) {
    sampler_parameter_count += set_samplers.size();
  }
  parameters.reserve(1 + set_layouts_.size() + sampler_parameter_count);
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

  auto *vertex_shader = AsD3D12<D3D12RHIShader>(desc.vertex_shader);
  auto *fragment_shader = AsD3D12<D3D12RHIShader>(desc.fragment_shader);
  if (!vertex_shader || !vertex_shader->IsValid() ||
      (!desc.color_attachments.empty() &&
       (!fragment_shader || !fragment_shader->IsValid()))) {
    return false;
  }

  std::unordered_map<uint32_t, RHIVertexBinding> bindings;
  for (const auto &binding : desc.vertex_bindings) {
    bindings[binding.binding] = binding;
  }
  std::vector<std::string> semantic_names;
  semantic_names.reserve(desc.vertex_attributes.size());
  std::vector<D3D12_INPUT_ELEMENT_DESC> input_elements;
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

  D3D12_GRAPHICS_PIPELINE_STATE_DESC native{};
  native.pRootSignature = root_signature_.Get();
  native.VS = vertex_shader->NativeBytecode();
  if (fragment_shader) {
    native.PS = fragment_shader->NativeBytecode();
  }
  native.InputLayout = {input_elements.data(),
                        static_cast<UINT>(input_elements.size())};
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
  return CheckHR(device_->NativeDevice()->CreateGraphicsPipelineState(
                     &native, IID_PPV_ARGS(&pipeline_state_)),
                 "graphics pipeline creation");
}

class D3D12RHIBindGroupPool;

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

bool D3D12RHICommandBuffer::AllocateTransient(
    uint32_t size, TransientAllocation *out) {
  if (!device_ || !out || size == 0) {
    return false;
  }
  constexpr size_t kAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
  constexpr size_t kDefaultPageSize = 1024u * 1024u;
  const size_t allocation_size = (static_cast<size_t>(size) + kAlignment - 1) &
                                 ~(kAlignment - 1);
  for (auto &page : transient_pages_) {
    const size_t offset = (page->cursor + kAlignment - 1) & ~(kAlignment - 1);
    if (offset <= page->capacity &&
        allocation_size <= page->capacity - offset) {
      page->cursor = offset + allocation_size;
      out->cpu = page->mapped + offset;
      out->gpu = page->resource->GetGPUVirtualAddress() + offset;
      out->size = size;
      return true;
    }
  }

  auto page = std::make_unique<TransientPage>();
  page->capacity = std::max(kDefaultPageSize, allocation_size);
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = page->capacity;
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12MA::ALLOCATION_DESC allocation_desc{};
  allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
  if (!device_->CreateAllocatedResource(
          allocation_desc, resource_desc, D3D12_RESOURCE_STATE_GENERIC_READ,
          &page->allocation, page->resource.ReleaseAndGetAddressOf())) {
    return false;
  }
  page->resource->SetName(L"Leisure frame-local transient shader data");
  D3D12_RANGE read_range{0, 0};
  void *mapped = nullptr;
  if (FAILED(page->resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  page->mapped = static_cast<uint8_t *>(mapped);
  page->cursor = allocation_size;
  out->cpu = page->mapped;
  out->gpu = page->resource->GetGPUVirtualAddress();
  out->size = size;
  transient_pages_.push_back(std::move(page));
  return true;
}

bool D3D12RHICommandBuffer::BindPipeline(IRHIPipeline *pipeline) {
  auto *native = AsD3D12<D3D12RHIPipeline>(pipeline);
  if (!recording_ || !native || !native->IsValid()) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary &&
      native->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->SetPipelineState(native->NativePipelineState());
  if (native->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    list_->SetComputeRootSignature(native->NativeRootSignature());
  } else {
    list_->SetGraphicsRootSignature(native->NativeRootSignature());
    list_->IASetPrimitiveTopology(native->NativeTopology());
  }
  current_pipeline_ = native;
  return true;
}

bool D3D12RHICommandBuffer::BindVertexBuffer(uint32_t binding,
                                             IRHIBuffer *buffer,
                                             uint64_t offset) {
  auto *native = AsD3D12<D3D12RHIBuffer>(buffer);
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics ||
      !native || !native->IsValid() || offset >= native->GetSize()) {
    return false;
  }
  const auto stride = current_pipeline_->VertexStride(binding);
  if (!stride || *stride == 0) {
    return false;
  }
  D3D12_VERTEX_BUFFER_VIEW view{};
  view.BufferLocation = native->GPUAddress() + offset;
  view.SizeInBytes = static_cast<UINT>(std::min<size_t>(
      native->GetSize() - static_cast<size_t>(offset), UINT_MAX));
  view.StrideInBytes = *stride;
  list_->IASetVertexBuffers(binding, 1, &view);
  return true;
}

bool D3D12RHICommandBuffer::BindIndexBuffer(IRHIBuffer *buffer,
                                            uint64_t offset) {
  auto *native = AsD3D12<D3D12RHIBuffer>(buffer);
  if (!recording_ || !native || !native->IsValid() ||
      offset >= native->GetSize()) {
    return false;
  }
  D3D12_INDEX_BUFFER_VIEW view{};
  view.BufferLocation = native->GPUAddress() + offset;
  view.SizeInBytes = static_cast<UINT>(std::min<size_t>(
      native->GetSize() - static_cast<size_t>(offset), UINT_MAX));
  view.Format = DXGI_FORMAT_R32_UINT;
  list_->IASetIndexBuffer(&view);
  return true;
}

bool D3D12RHICommandBuffer::SetViewport(float x, float y, float width,
                                        float height, float min_depth,
                                        float max_depth) {
  if (!recording_ || width < 0.0f || height < 0.0f || min_depth < 0.0f ||
      max_depth > 1.0f || min_depth > max_depth) {
    return false;
  }
  const D3D12_VIEWPORT viewport{x, y, width, height, min_depth, max_depth};
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (has_bundle_viewport_ &&
        std::memcmp(&bundle_viewport_, &viewport, sizeof(viewport)) != 0) {
      return false;
    }
    bundle_viewport_ = viewport;
    has_bundle_viewport_ = true;
    return true;
  }
  list_->RSSetViewports(1, &viewport);
  return true;
}

bool D3D12RHICommandBuffer::SetScissor(int32_t x, int32_t y, uint32_t width,
                                       uint32_t height) {
  if (!recording_) {
    return false;
  }
  const int64_t right = static_cast<int64_t>(x) + width;
  const int64_t bottom = static_cast<int64_t>(y) + height;
  if (right > LONG_MAX || bottom > LONG_MAX) {
    return false;
  }
  const D3D12_RECT scissor{x, y, static_cast<LONG>(right),
                           static_cast<LONG>(bottom)};
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (has_bundle_scissor_ &&
        std::memcmp(&bundle_scissor_, &scissor, sizeof(scissor)) != 0) {
      return false;
    }
    bundle_scissor_ = scissor;
    has_bundle_scissor_ = true;
    return true;
  }
  list_->RSSetScissorRects(1, &scissor);
  return true;
}

bool D3D12RHICommandBuffer::SetTransientShaderData(
    IRHIPipeline *pipeline, uint32_t stage_flags, uint32_t offset,
    uint32_t size, const void *data) {
  auto *native = AsD3D12<D3D12RHIPipeline>(pipeline);
  if (!recording_ || native != current_pipeline_ || !data || size == 0 ||
      native->TransientDataRootParameter() < 0 ||
      offset > native->TransientDataSize() ||
      size > native->TransientDataSize() - offset) {
    return false;
  }
  (void)stage_flags;
  TransientAllocation next;
  if (!AllocateTransient(native->TransientDataSize(), &next)) {
    return false;
  }
  std::memset(next.cpu, 0, next.size);
  if (const auto previous = transient_allocations_.find(native);
      previous != transient_allocations_.end()) {
    std::memcpy(next.cpu, previous->second.cpu,
                std::min(next.size, previous->second.size));
  }
  std::memcpy(next.cpu + offset, data, size);
  transient_allocations_[native] = next;
  const UINT parameter =
      static_cast<UINT>(native->TransientDataRootParameter());
  if (native->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    list_->SetComputeRootConstantBufferView(parameter, next.gpu);
  } else {
    list_->SetGraphicsRootConstantBufferView(parameter, next.gpu);
  }
  return true;
}

bool D3D12RHICommandBuffer::Draw(uint32_t vertex_count,
                                 uint32_t instance_count,
                                 uint32_t first_vertex,
                                 uint32_t first_instance) {
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->DrawInstanced(vertex_count, instance_count, first_vertex,
                       first_instance);
  return true;
}

bool D3D12RHICommandBuffer::DrawIndexed(uint32_t index_count,
                                        uint32_t instance_count,
                                        uint32_t first_index,
                                        int32_t vertex_offset,
                                        uint32_t first_instance) {
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->DrawIndexedInstanced(index_count, instance_count, first_index,
                              vertex_offset, first_instance);
  return true;
}

bool D3D12RHICommandBuffer::BindBindGroup(IRHIPipeline *pipeline,
                                          IRHIBindGroup *bind_group,
                                          uint32_t set_index) {
  auto *native_pipeline = AsD3D12<D3D12RHIPipeline>(pipeline);
  auto *group = AsD3D12<D3D12RHIBindGroup>(bind_group);
  if (!recording_ || native_pipeline != current_pipeline_ || !group ||
      !group->IsValid() || group->Set() != set_index) {
    return false;
  }
  const auto *layout = native_pipeline->SetLayout(set_index);
  if (!layout) {
    return false;
  }
  std::array<ID3D12DescriptorHeap *, 2> heaps{};
  UINT heap_count = 0;
  heaps[heap_count++] = group->Pool()->ResourceHeap();
  if (group->Pool()->SamplerHeap()) {
    heaps[heap_count++] = group->Pool()->SamplerHeap();
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (bundle_descriptor_heap_count_ > 0 &&
        (bundle_descriptor_heap_count_ != heap_count ||
         !std::equal(heaps.begin(), heaps.begin() + heap_count,
                     bundle_descriptor_heaps_.begin()))) {
      return false;
    }
    bundle_descriptor_heaps_ = heaps;
    bundle_descriptor_heap_count_ = heap_count;
  }
  list_->SetDescriptorHeaps(heap_count, heaps.data());
  if (native_pipeline->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    if (layout->resource_parameter >= 0) {
      list_->SetComputeRootDescriptorTable(layout->resource_parameter,
                                           group->Resources().gpu);
    }
    for (const auto &[binding, root_parameter] :
         layout->sampler_parameters) {
      const auto sampler = group->Sampler(binding);
      if (!sampler) {
        return false;
      }
      list_->SetComputeRootDescriptorTable(root_parameter, *sampler);
    }
  } else {
    if (layout->resource_parameter >= 0) {
      list_->SetGraphicsRootDescriptorTable(layout->resource_parameter,
                                            group->Resources().gpu);
    }
    for (const auto &[binding, root_parameter] :
         layout->sampler_parameters) {
      const auto sampler = group->Sampler(binding);
      if (!sampler) {
        return false;
      }
      list_->SetGraphicsRootDescriptorTable(root_parameter, *sampler);
    }
  }
  return true;
}

bool D3D12RHICommandBuffer::Dispatch(uint32_t group_count_x,
                                     uint32_t group_count_y,
                                     uint32_t group_count_z) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Compute ||
      group_count_x == 0 || group_count_y == 0 || group_count_z == 0) {
    return false;
  }
  list_->Dispatch(group_count_x, group_count_y, group_count_z);
  return true;
}

struct D3D12IBLBakeConstants {
  uint32_t face_index = 0;
  float roughness = 0.0f;
  float padding[2] = {0.0f, 0.0f};
};

struct D3D12IBLPipelineResources {
  std::unique_ptr<D3D12RHIShader> vertex_shader;
  std::unique_ptr<D3D12RHIShader> fragment_shader;
  std::unique_ptr<D3D12RHIPipeline> pipeline;
};

std::unique_ptr<D3D12RHIShader>
CreateD3D12IBLShader(const std::filesystem::path &path,
                     RHIShaderStage stage) {
  RHIShaderArtifact artifact;
  artifact.stage = stage;
  artifact.target = RHIShaderTarget::DXIL;
  artifact.source_path = PathToUtf8(path);
  artifact.entry_point = "main";
  std::filesystem::path packaged_path = path;
  packaged_path.replace_extension(".dxil");
  ShaderCompilerResult<std::vector<uint8_t>> compiled;
  if (ShaderCompiler::IsCachedArtifactCurrent(path, packaged_path)) {
    artifact.artifact_path = PathToUtf8(packaged_path);
    compiled = ShaderCompiler::ReadBinaryFile(artifact.artifact_path);
  } else {
    artifact.artifact_path =
        PathToUtf8(ShaderCompiler::BuildArtifactCachePath(artifact, ".dxil"));
    compiled = ShaderCompiler::CompileSlangToBinary(
        artifact.source_path, artifact.target, artifact.entry_point,
        artifact.artifact_path);
  }
  if (!compiled) {
    LOG_ERROR("Failed to compile D3D12 IBL shader '{}': {}", PathToUtf8(path),
              compiled.message);
    return nullptr;
  }
  artifact.binary = std::move(compiled.value);
  auto shader = std::make_unique<D3D12RHIShader>(artifact);
  return shader->IsValid() ? std::move(shader) : nullptr;
}

bool CreateD3D12IBLPipeline(
    D3D12RHIDevice *device, const std::filesystem::path &vertex_path,
    const std::filesystem::path &fragment_path, RHIFormat target_format,
    bool has_source_texture, bool has_constants,
    D3D12IBLPipelineResources *out) {
  if (!device || !out) {
    return false;
  }
  out->vertex_shader =
      CreateD3D12IBLShader(vertex_path, RHIShaderStage::Vertex);
  out->fragment_shader =
      CreateD3D12IBLShader(fragment_path, RHIShaderStage::Fragment);
  if (!out->vertex_shader || !out->fragment_shader) {
    return false;
  }

  RHIPipelineDesc desc{};
  desc.vertex_shader = out->vertex_shader.get();
  desc.fragment_shader = out->fragment_shader.get();
  desc.vertex_bindings.push_back({
      .binding = 0,
      .stride = sizeof(float) * 4u,
      .input_rate = InputRate::Vertex,
  });
  desc.vertex_attributes.push_back({
      .location = 0,
      .semantic = RHIVertexSemantic::Position,
      .binding = 0,
      .offset = 0,
      .format = RHIFormat::R32G32_SFLOAT,
  });
  desc.vertex_attributes.push_back({
      .location = 1,
      .semantic = RHIVertexSemantic::TexCoord,
      .binding = 0,
      .offset = sizeof(float) * 2u,
      .format = RHIFormat::R32G32_SFLOAT,
  });
  desc.topology = Topology::TriangleList;
  desc.cull_mode = CullMode::None;
  desc.depth_test_enable = false;
  desc.depth_write_enable = false;
  desc.color_attachments = {{.format = target_format}};
  if (has_constants) {
    desc.transient_shader_data_size = sizeof(D3D12IBLBakeConstants);
    desc.transient_shader_data_stage_flags = ShaderStage::Fragment;
    desc.fragment_transient_data_binding = 0;
  }
  if (has_source_texture) {
    desc.bind_group_bindings.push_back({
        .set = 0,
        .binding = 0,
        .descriptor_type = RHIDescriptorType::CombinedImageSampler,
        .descriptor_count = 1,
        .stage_flags = ShaderStage::Fragment,
    });
  }
  out->pipeline = std::make_unique<D3D12RHIPipeline>(device, desc);
  return out->pipeline->IsValid();
}

bool RecordD3D12IBLPass(D3D12RHICommandBuffer *command_buffer,
                        D3D12RHIPipeline *pipeline,
                        D3D12RHIBuffer *vertex_buffer,
                        D3D12RHITexture *target, uint32_t face, uint32_t mip,
                        uint32_t width, uint32_t height,
                        IRHIBindGroup *source_group,
                        const D3D12IBLBakeConstants *constants) {
  if (!command_buffer || !pipeline || !vertex_buffer || !target ||
      face >= target->GetLayerCount() || mip >= target->GetMipLevels() ||
      target->RTV(face, mip).ptr == 0) {
    return false;
  }
  RecordTextureTransition(command_buffer->NativeList(), target, face, mip,
                          RHITextureState::ColorAttachment);
  const D3D12_CPU_DESCRIPTOR_HANDLE rtv = target->RTV(face, mip);
  command_buffer->NativeList()->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  constexpr float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  command_buffer->NativeList()->ClearRenderTargetView(rtv, clear_color, 0,
                                                       nullptr);
  if (!command_buffer->BindPipeline(pipeline) ||
      !command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                                   static_cast<float>(height), 0.0f, 1.0f) ||
      !command_buffer->SetScissor(0, 0, width, height) ||
      !command_buffer->BindVertexBuffer(0, vertex_buffer, 0) ||
      (source_group &&
       !command_buffer->BindBindGroup(pipeline, source_group, 0)) ||
      (constants &&
       !command_buffer->SetTransientShaderData(
           pipeline, ShaderStage::Fragment, 0, sizeof(*constants),
           constants)) ||
      !command_buffer->Draw(3, 1, 0, 0)) {
    return false;
  }
  RecordTextureTransition(command_buffer->NativeList(), target, face, mip,
                          RHITextureState::ShaderRead);
  return true;
}

bool SubmitD3D12IBLBake(D3D12RHIDevice *device,
                        D3D12RHICommandBuffer *command_buffer) {
  auto fence = device ? device->CreateTimelineFence(0) : nullptr;
  auto *queue = device ? device->GetQueue(RHIQueueType::Graphics) : nullptr;
  return fence && queue && command_buffer && command_buffer->End() &&
         queue->Submit({.command_buffers = {command_buffer},
                        .signal_fences = {{fence.get(), 1}}}) &&
         fence->Wait(1, UINT64_MAX);
}

bool D3D12RHICommandBuffer::ResourceBarrier(
    const std::vector<RHITextureBarrier> &texture_barriers,
    const std::vector<RHIBufferBarrier> &buffer_barriers,
    const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  std::vector<D3D12_RESOURCE_BARRIER> native_barriers;
  native_barriers.reserve(texture_barriers.size() + buffer_barriers.size() +
                          backbuffer_barriers.size());
  for (const RHITextureBarrier &barrier : texture_barriers) {
    auto *texture = AsD3D12<D3D12RHITexture>(barrier.texture);
    if (!texture || !texture->IsValid() ||
        barrier.base_mip >= texture->GetMipLevels() ||
        barrier.base_layer >= texture->GetLayerCount()) {
      return false;
    }
    const uint32_t mip_count =
        barrier.mip_count == 0
            ? texture->GetMipLevels() - barrier.base_mip
            : barrier.mip_count;
    const uint32_t layer_count =
        barrier.layer_count == 0
            ? texture->GetLayerCount() - barrier.base_layer
            : barrier.layer_count;
    if (mip_count > texture->GetMipLevels() - barrier.base_mip ||
        layer_count > texture->GetLayerCount() - barrier.base_layer) {
      return false;
    }
    for (uint32_t layer = barrier.base_layer;
         layer < barrier.base_layer + layer_count; ++layer) {
      for (uint32_t mip = barrier.base_mip;
           mip < barrier.base_mip + mip_count; ++mip) {
        const D3D12_RESOURCE_STATES before = ToD3D12TextureState(
            texture->GetState(layer, mip));
        const D3D12_RESOURCE_STATES after =
            ToD3D12TextureState(barrier.after_state);
        if (before == after) {
          if (after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            D3D12_RESOURCE_BARRIER native{};
            native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            native.UAV.pResource = texture->NativeResource();
            native_barriers.push_back(native);
          }
        } else {
          D3D12_RESOURCE_BARRIER native{};
          native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          native.Transition.pResource = texture->NativeResource();
          native.Transition.StateBefore = before;
          native.Transition.StateAfter = after;
          native.Transition.Subresource =
              texture->NativeSubresource(layer, mip);
          native_barriers.push_back(native);
        }
        texture->SetState(barrier.after_state, layer, mip);
      }
    }
  }
  for (const RHIBufferBarrier &barrier : buffer_barriers) {
    auto *buffer = AsD3D12<D3D12RHIBuffer>(barrier.buffer);
    if (!buffer || !buffer->IsValid()) {
      return false;
    }
    const D3D12_RESOURCE_STATES before = buffer->NativeState();
    const D3D12_RESOURCE_STATES after = ToD3D12BufferState(barrier.after_state);
    if (before == after) {
      if (after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER native{};
        native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        native.UAV.pResource = buffer->NativeResource();
        native_barriers.push_back(native);
      }
      continue;
    }
    D3D12_RESOURCE_BARRIER native{};
    native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    native.Transition.pResource = buffer->NativeResource();
    native.Transition.StateBefore = before;
    native.Transition.StateAfter = after;
    native.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    native_barriers.push_back(native);
    buffer->SetNativeState(after);
  }
  for (const RHIBackbufferBarrier &barrier : backbuffer_barriers) {
    auto *swapchain = AsD3D12<D3D12RHISwapchain>(barrier.swapchain);
    if (!swapchain || barrier.image_index >= swapchain->GetImageCount() ||
        !swapchain->Backbuffer(barrier.image_index) ||
        swapchain->State(barrier.image_index) != barrier.before_state) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(barrier.before_state);
    const D3D12_RESOURCE_STATES after =
        ToD3D12TextureState(barrier.after_state);
    if (before != after) {
      D3D12_RESOURCE_BARRIER native{};
      native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      native.Transition.pResource =
          swapchain->Backbuffer(barrier.image_index);
      native.Transition.StateBefore = before;
      native.Transition.StateAfter = after;
      native.Transition.Subresource = 0;
      native_barriers.push_back(native);
    }
    swapchain->SetState(barrier.image_index, barrier.after_state);
  }
  if (!native_barriers.empty()) {
    list_->ResourceBarrier(static_cast<UINT>(native_barriers.size()),
                           native_barriers.data());
  }
  return true;
}

} // namespace

std::unique_ptr<IRHIDevice>
CreateD3D12RHIDevice(const RHIDeviceConfig &config) {
  return std::make_unique<D3D12RHIDevice>(config);
}

std::unique_ptr<IRHIBuffer> CreateD3D12RHIBuffer(
    IRHIDevice *device, const RHIBufferDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBuffer>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}

std::unique_ptr<IRHIShader> CreateD3D12RHIShader(
    IRHIDevice *device, const RHIShaderArtifact &artifact) {
  if (!AsD3D12<D3D12RHIDevice>(device)) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIShader>(artifact);
  return result->IsValid() ? std::move(result) : nullptr;
}

std::unique_ptr<IRHISwapchain> CreateD3D12RHISwapchain() {
  return std::make_unique<D3D12RHISwapchain>();
}
std::unique_ptr<IRHIPipeline> CreateD3D12RHIPipeline(
    IRHIDevice *device, const RHIPipelineDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIPipeline>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHITexture> CreateD3D12RHITexture(
    IRHIDevice *device, const RHITextureDataDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHITexture>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHITexture> CreateD3D12RHITexture2D(
    IRHIDevice *device, uint32_t width, uint32_t height, RHIFormat format,
    RHITextureUsage usage, const void *data) {
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = format;
  desc.usage = usage;
  if (data) {
    const size_t row_bytes =
        IsBlockCompressed(format)
            ? static_cast<size_t>((width + 3u) / 4u) *
                  FormatBytesPerBlock(format)
            : static_cast<size_t>(width) * FormatBytesPerBlock(format);
    const uint32_t rows =
        IsBlockCompressed(format) ? (height + 3u) / 4u : height;
    desc.subresources.push_back({.data = data,
                                 .data_size = row_bytes * rows,
                                 .width = width,
                                 .height = height});
  }
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHITexture> CreateD3D12RHICubeMap(
    IRHIDevice *device, uint32_t face_size, RHIFormat format,
    RHITextureUsage usage, uint32_t mip_levels, const CubeMapFaceData *faces) {
  if (mip_levels == 0) {
    mip_levels = 1;
    for (uint32_t size = face_size; size > 1; size >>= 1u) {
      ++mip_levels;
    }
  }
  RHITextureDataDesc desc;
  desc.width = face_size;
  desc.height = face_size;
  desc.layers = 6;
  desc.mip_levels = mip_levels;
  desc.format = format;
  desc.usage = usage;
  desc.cube_compatible = true;
  if (faces) {
    const size_t row_bytes =
        IsBlockCompressed(format)
            ? static_cast<size_t>((face_size + 3u) / 4u) *
                  FormatBytesPerBlock(format)
            : static_cast<size_t>(face_size) * FormatBytesPerBlock(format);
    const uint32_t rows =
        IsBlockCompressed(format) ? (face_size + 3u) / 4u : face_size;
    for (uint32_t face = 0; face < 6; ++face) {
      if (faces[face].data) {
        desc.subresources.push_back(
            {.data = faces[face].data,
             .data_size = row_bytes * rows,
             .width = faces[face].width == 0 ? face_size : faces[face].width,
             .height =
                 faces[face].height == 0 ? face_size : faces[face].height,
             .array_layer = face});
      }
    }
  }
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHITexture> CreateD3D12RHITextureArray(
    IRHIDevice *device, uint32_t width, uint32_t height, uint32_t layers,
    RHIFormat format, RHITextureUsage usage) {
  RHITextureDataDesc desc;
  desc.width = width;
  desc.height = height;
  desc.layers = layers;
  desc.format = format;
  desc.usage = usage;
  return CreateD3D12RHITexture(device, desc);
}
std::unique_ptr<IRHISampler> CreateD3D12RHISampler(
    IRHIDevice *device, const RHISamplerDesc &desc) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHISampler>(native, desc);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHIBindGroupLayout> CreateD3D12RHIBindGroupLayout(
    IRHIDevice *device,
    const std::vector<RHIBindGroupLayoutBinding> &bindings) {
  if (!AsD3D12<D3D12RHIDevice>(device)) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBindGroupLayout>(bindings);
  return result->IsValid() ? std::move(result) : nullptr;
}
std::unique_ptr<IRHIBindGroupPool> CreateD3D12RHIBindGroupPool(
    IRHIDevice *device, uint32_t max_sets,
    const std::vector<RHIDescriptorType> &) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  if (!native) {
    return nullptr;
  }
  auto result = std::make_unique<D3D12RHIBindGroupPool>(native, max_sets);
  return result->IsValid() ? std::move(result) : nullptr;
}

bool BakeEnvironmentIBLWithD3D12(
    IRHIDevice *device, const std::string &engine_shader_directory,
    const float *hdr_data, int hdr_width, int hdr_height,
    uint32_t env_cube_size, RHIEnvironmentIBLBakeResult *out_result) {
  auto *native_device = AsD3D12<D3D12RHIDevice>(device);
  if (!native_device || !hdr_data || hdr_width <= 0 || hdr_height <= 0 ||
      env_cube_size == 0 || !out_result) {
    return false;
  }

  constexpr RHIFormat kEnvironmentFormat =
      RHIFormat::R16G16B16A16_SFLOAT;
  constexpr RHIFormat kLUTFormat = RHIFormat::R16G16_SFLOAT;
  constexpr uint32_t kIrradianceSize = 32;
  constexpr uint32_t kPrefilteredSize = 128;
  constexpr uint32_t kPrefilteredMipLevels = 5;
  constexpr uint32_t kBRDFLUTSize = 256;
  LOG_INFO("Baking D3D12 IBL textures on GPU: env={}x{}, irradiance={}x{}, "
           "prefilter={}x{} ({} mips), BRDF LUT={}x{}",
           env_cube_size, env_cube_size, kIrradianceSize, kIrradianceSize,
           kPrefilteredSize, kPrefilteredSize, kPrefilteredMipLevels,
           kBRDFLUTSize, kBRDFLUTSize);

  auto equirect_texture = CreateRHITexture(
      device, static_cast<uint32_t>(hdr_width),
      static_cast<uint32_t>(hdr_height), RHIFormat::R32G32B32A32_SFLOAT,
      RHITextureUsage::Sampled, hdr_data);
  auto environment = CreateRHICubeMap(
      device, env_cube_size, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
      nullptr);
  auto irradiance = CreateRHICubeMap(
      device, kIrradianceSize, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, 1,
      nullptr);
  auto prefiltered = CreateRHICubeMap(
      device, kPrefilteredSize, kEnvironmentFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
      kPrefilteredMipLevels, nullptr);
  auto brdf_lut = CreateRHITexture(
      device, kBRDFLUTSize, kBRDFLUTSize, kLUTFormat,
      RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled, nullptr);

  RHISamplerDesc clamp_sampler_desc;
  clamp_sampler_desc.min_filter = RHISamplerFilter::Linear;
  clamp_sampler_desc.mag_filter = RHISamplerFilter::Linear;
  clamp_sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
  clamp_sampler_desc.max_lod = 0.0f;
  auto equirect_sampler = CreateRHISampler(device, clamp_sampler_desc);
  auto environment_sampler = CreateRHISampler(device, clamp_sampler_desc);
  if (!equirect_texture || !environment || !irradiance || !prefiltered ||
      !brdf_lut || !equirect_sampler || !environment_sampler) {
    LOG_ERROR("Failed to create D3D12 IBL bake resources");
    return false;
  }

  auto *native_equirect =
      AsD3D12<D3D12RHITexture>(equirect_texture.get());
  auto *native_environment = AsD3D12<D3D12RHITexture>(environment.get());
  auto *native_irradiance = AsD3D12<D3D12RHITexture>(irradiance.get());
  auto *native_prefiltered = AsD3D12<D3D12RHITexture>(prefiltered.get());
  auto *native_brdf_lut = AsD3D12<D3D12RHITexture>(brdf_lut.get());
  if (!native_equirect || !native_environment || !native_irradiance ||
      !native_prefiltered || !native_brdf_lut) {
    return false;
  }

  const std::filesystem::path shader_directory = PathFromUtf8(engine_shader_directory);
  D3D12IBLPipelineResources equirect_pipeline;
  D3D12IBLPipelineResources irradiance_pipeline;
  D3D12IBLPipelineResources prefilter_pipeline;
  D3D12IBLPipelineResources brdf_pipeline;
  if (!CreateD3D12IBLPipeline(
          native_device, shader_directory / "equirect_to_cube.vert.slang",
          shader_directory / "equirect_to_cube.frag.slang",
          kEnvironmentFormat, true, true, &equirect_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device,
          shader_directory / "irradiance_convolution.vert.slang",
          shader_directory / "irradiance_convolution.frag.slang",
          kEnvironmentFormat, true, true, &irradiance_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device, shader_directory / "prefilter.vert.slang",
          shader_directory / "prefilter.frag.slang", kEnvironmentFormat,
          true, true, &prefilter_pipeline) ||
      !CreateD3D12IBLPipeline(
          native_device, shader_directory / "brdf_lut.vert.slang",
          shader_directory / "brdf_lut.frag.slang", kLUTFormat, false, false,
          &brdf_pipeline)) {
    LOG_ERROR("Failed to create D3D12 IBL bake pipelines");
    return false;
  }

  // D3D12 maps NDC +Y to the framebuffer's top edge. Assign v=0 there so
  // native IBL render targets retain the engine's canonical top-left UV
  // orientation. Metal uses the same mapping; Vulkan's native IBL bake uses
  // a positive-height viewport, where NDC -Y maps to the top instead.
  constexpr std::array<float, 12> fullscreen_vertices = {
      -1.0f, -1.0f, 0.0f, 1.0f, 3.0f, -1.0f,
      2.0f,  1.0f,  -1.0f, 3.0f, 0.0f, -1.0f,
  };
  RHIBufferDesc vertex_desc;
  vertex_desc.size = sizeof(fullscreen_vertices);
  vertex_desc.usage = RHIBufferUsage::Vertex;
  vertex_desc.memory_class = RHIMemoryClass::GpuOnly;
  vertex_desc.initial_data = fullscreen_vertices.data();
  vertex_desc.debug_name = "D3D12 IBL fullscreen triangle";
  auto vertex_buffer =
      std::make_unique<D3D12RHIBuffer>(native_device, vertex_desc);
  if (!vertex_buffer->IsValid()) {
    return false;
  }

  D3D12RHIBindGroupPool bind_group_pool(native_device, 2);
  if (!bind_group_pool.IsValid()) {
    return false;
  }
  auto equirect_group =
      bind_group_pool.AllocateBindGroup(equirect_pipeline.pipeline.get(), 0);
  auto environment_group =
      bind_group_pool.AllocateBindGroup(irradiance_pipeline.pipeline.get(), 0);
  if (!equirect_group || !environment_group) {
    return false;
  }
  bind_group_pool.WriteImageSampler(equirect_group.get(), 0,
                                    equirect_texture.get(),
                                    equirect_sampler.get());
  bind_group_pool.WriteImageSampler(environment_group.get(), 0,
                                    environment.get(),
                                    environment_sampler.get());

  auto command_buffer =
      std::make_unique<D3D12RHICommandBuffer>(native_device,
                                              RHICommandBufferDesc{});
  if (!command_buffer->NativeList() || !command_buffer->Begin()) {
    return false;
  }
  for (uint32_t face = 0; face < 6; ++face) {
    D3D12IBLBakeConstants constants;
    constants.face_index = face;
    if (!RecordD3D12IBLPass(
            command_buffer.get(), equirect_pipeline.pipeline.get(),
            vertex_buffer.get(), native_environment, face, 0, env_cube_size,
            env_cube_size, equirect_group.get(), &constants)) {
      return false;
    }
  }
  for (uint32_t face = 0; face < 6; ++face) {
    D3D12IBLBakeConstants constants;
    constants.face_index = face;
    if (!RecordD3D12IBLPass(
            command_buffer.get(), irradiance_pipeline.pipeline.get(),
            vertex_buffer.get(), native_irradiance, face, 0,
            kIrradianceSize, kIrradianceSize, environment_group.get(),
            &constants)) {
      return false;
    }
  }
  for (uint32_t mip = 0; mip < kPrefilteredMipLevels; ++mip) {
    const uint32_t size = std::max(1u, kPrefilteredSize >> mip);
    for (uint32_t face = 0; face < 6; ++face) {
      D3D12IBLBakeConstants constants;
      constants.face_index = face;
      constants.roughness = static_cast<float>(mip) /
                            static_cast<float>(kPrefilteredMipLevels - 1);
      if (!RecordD3D12IBLPass(
              command_buffer.get(), prefilter_pipeline.pipeline.get(),
              vertex_buffer.get(), native_prefiltered, face, mip, size, size,
              environment_group.get(), &constants)) {
        return false;
      }
    }
  }
  if (!RecordD3D12IBLPass(
          command_buffer.get(), brdf_pipeline.pipeline.get(),
          vertex_buffer.get(), native_brdf_lut, 0, 0, kBRDFLUTSize,
          kBRDFLUTSize, nullptr, nullptr) ||
      !SubmitD3D12IBLBake(native_device, command_buffer.get())) {
    LOG_ERROR("Failed to submit D3D12 IBL bake commands");
    return false;
  }

  RHISamplerDesc prefilter_sampler_desc = clamp_sampler_desc;
  prefilter_sampler_desc.max_lod =
      static_cast<float>(kPrefilteredMipLevels - 1);
  out_result->skybox_texture = std::move(environment);
  out_result->skybox_sampler = std::move(environment_sampler);
  out_result->skybox_size = env_cube_size;
  out_result->irradiance_texture = std::move(irradiance);
  out_result->irradiance_sampler =
      CreateRHISampler(device, clamp_sampler_desc);
  out_result->irradiance_size = kIrradianceSize;
  out_result->prefiltered_texture = std::move(prefiltered);
  out_result->prefiltered_sampler =
      CreateRHISampler(device, prefilter_sampler_desc);
  out_result->prefiltered_size = kPrefilteredSize;
  out_result->prefiltered_mip_levels = kPrefilteredMipLevels;
  out_result->brdf_lut_texture = std::move(brdf_lut);
  out_result->brdf_lut_sampler =
      CreateRHISampler(device, clamp_sampler_desc);
  out_result->brdf_lut_size = kBRDFLUTSize;
  if (!out_result->irradiance_sampler || !out_result->prefiltered_sampler ||
      !out_result->brdf_lut_sampler) {
    return false;
  }
  LOG_INFO("D3D12 IBL textures baked successfully on GPU");
  return true;
}

ID3D12Device *GetD3D12NativeDevice(IRHIDevice *device) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  return native ? native->NativeDevice() : nullptr;
}

ID3D12CommandQueue *GetD3D12NativeGraphicsQueue(IRHIDevice *device) {
  auto *native = AsD3D12<D3D12RHIDevice>(device);
  return native ? native->NativeGraphicsQueue() : nullptr;
}

ID3D12GraphicsCommandList *
GetD3D12NativeCommandList(IRHICommandBuffer *command_buffer) {
  auto *native = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
  return native ? native->NativeList() : nullptr;
}

bool CopyD3D12TextureSRV(IRHIDevice *device, IRHITexture *texture,
                         D3D12_CPU_DESCRIPTOR_HANDLE destination) {
  auto *native_device = AsD3D12<D3D12RHIDevice>(device);
  auto *native_texture = AsD3D12<D3D12RHITexture>(texture);
  if (!native_device || !native_texture || !native_texture->IsValid() ||
      !native_texture->HasSRV() || destination.ptr == 0) {
    return false;
  }
  native_device->NativeDevice()->CopyDescriptorsSimple(
      1, destination, native_texture->SRV(),
      D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  return true;
}

} // namespace leisure
