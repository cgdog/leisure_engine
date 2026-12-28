#include "d3d12_rhi_internal.h"
#include "leisure/core/logger.h"

namespace leisure::d3d12_detail {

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
namespace {

bool SelectD3D12Adapter(IDXGIFactory6* factory,
                        const RHIDeviceConfig& config,
                        ComPtr<IDXGIAdapter1>& out_adapter) {
  if (config.adapter_preference == RHIAdapterPreference::Software) {
    if (config.adapter_index && *config.adapter_index != 0u) {
      LOG_ERROR("D3D12 software adapter index {} is invalid; WARP is index 0",
                *config.adapter_index);
      return false;
    }
    if (!CheckHR(factory->EnumWarpAdapter(IID_PPV_ARGS(&out_adapter)),
                 "WARP adapter enumeration")) {
      return false;
    }
    DXGI_ADAPTER_DESC1 desc{};
    out_adapter->GetDesc1(&desc);
    LOG_INFO("D3D12 compatible adapter [0]: {} (software/WARP)",
             ToUTF8(desc.Description));
  } else {
    DXGI_GPU_PREFERENCE preference = DXGI_GPU_PREFERENCE_UNSPECIFIED;
    if (config.adapter_preference ==
        RHIAdapterPreference::HighPerformance) {
      preference = DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;
    } else if (config.adapter_preference ==
               RHIAdapterPreference::MinimumPower) {
      preference = DXGI_GPU_PREFERENCE_MINIMUM_POWER;
    }
    uint32_t compatible_index = 0;
    for (UINT native_index = 0;; ++native_index) {
      ComPtr<IDXGIAdapter1> candidate;
      const HRESULT enumeration = factory->EnumAdapterByGpuPreference(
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
        if (!config.adapter_index ||
            *config.adapter_index == compatible_index) {
          out_adapter = std::move(candidate);
          break;
        }
        ++compatible_index;
      }
    }
  }
  return true;
}

}  // namespace

namespace {

struct D3D12DebugFeatureSetup {
  UINT factory_flags = 0;
  bool debug_layer_enabled = false;
  bool dred_enabled = false;
};

D3D12DebugFeatureSetup EnableD3D12DebugFeatures(bool enable) {
  D3D12DebugFeatureSetup setup;
  if (enable) {
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> dred_settings;
    if (SUCCEEDED(
            D3D12GetDebugInterface(IID_PPV_ARGS(&dred_settings)))) {
      dred_settings->SetAutoBreadcrumbsEnablement(
          D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetBreadcrumbContextEnablement(
          D3D12_DRED_ENABLEMENT_FORCED_ON);
      setup.dred_enabled = true;
    } else {
      LOG_WARN("D3D12 DRED was requested but is unavailable");
    }
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
      debug->EnableDebugLayer();
      setup.factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
      setup.debug_layer_enabled = true;
    } else {
      LOG_WARN("D3D12 debug layer was requested but is unavailable");
    }
  }
  return setup;
}

}  // namespace

namespace {

void ConfigureD3D12InfoQueue(ID3D12Device* device,
                             ComPtr<ID3D12InfoQueue1>& info_queue,
                             DWORD& callback_cookie,
                             bool& callback_registered) {
  if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&info_queue)))) {
    std::array<D3D12_MESSAGE_ID, 2> ignored_advisories = {
        D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
        D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
    };
    D3D12_INFO_QUEUE_FILTER storage_filter{};
    storage_filter.DenyList.NumIDs =
        static_cast<UINT>(ignored_advisories.size());
    storage_filter.DenyList.pIDList = ignored_advisories.data();
    info_queue->AddStorageFilterEntries(&storage_filter);
    if (IsDebuggerPresent()) {
      info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION,
                                      TRUE);
      info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
    }
    if (SUCCEEDED(info_queue->RegisterMessageCallback(
            &D3D12DebugMessageCallback,
            D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr,
            &callback_cookie))) {
      callback_registered = true;
    } else {
      LOG_WARN("D3D12 InfoQueue callback registration failed");
    }
  } else {
    LOG_WARN("D3D12 InfoQueue was requested but is unavailable");
  }
}

}  // namespace

bool D3D12RHIDevice::CreateDevice() {
  const D3D12DebugFeatureSetup debug_setup =
      EnableD3D12DebugFeatures(config_.enable_debug_validation);
  if (!CheckHR(CreateDXGIFactory2(debug_setup.factory_flags,
                                  IID_PPV_ARGS(&factory_)),
               "DXGI factory creation")) {
    return false;
  }
  if (!SelectD3D12Adapter(factory_.Get(), config_, adapter_)) {
    return false;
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
    ConfigureD3D12InfoQueue(device_.Get(), info_queue_,
                            info_queue_callback_cookie_,
                            info_queue_callback_registered_);
    LOG_INFO("D3D12 diagnostics: DebugLayer={}, DRED={}, InfoQueue={}",
             debug_setup.debug_layer_enabled, debug_setup.dred_enabled,
             static_cast<bool>(info_queue_));
  }

  return true;
}

bool D3D12RHIDevice::CreateGraphicsQueue() {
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

  return true;
}

bool D3D12RHIDevice::CreateAllocator() {
  D3D12MA::ALLOCATOR_DESC allocator_desc{};
  allocator_desc.pDevice = device_.Get();
  allocator_desc.pAdapter = adapter_.Get();
  if (!CheckHR(D3D12MA::CreateAllocator(&allocator_desc, &allocator_),
               "D3D12MA allocator creation")) {
    return false;
  }

  return true;
}

bool D3D12RHIDevice::InitializeDescriptorArenas() {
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

  return true;
}

bool D3D12RHIDevice::Initialize() {
  if (device_) {
    return true;
  }

  if (!CreateDevice()) {
    return false;
  }

  DXGI_ADAPTER_DESC1 adapter_desc{};
  adapter_->GetDesc1(&adapter_desc);
  device_name_ = ToUTF8(adapter_desc.Description);

  if (!CreateGraphicsQueue()) {
    return false;
  }
  if (!CreateAllocator()) {
    return false;
  }
  if (!InitializeDescriptorArenas()) {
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
  capabilities.supports_wireframe = true;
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

D3D12ImmediateSubmission::~D3D12ImmediateSubmission() {
  if (submitted_ && CompletedValue() == 0) {
    Wait();
  }
}

bool D3D12ImmediateSubmission::Wait() const {
  return fence_->Wait(1, UINT64_MAX);
}

std::unique_ptr<D3D12ImmediateSubmission> D3D12RHIDevice::SubmitImmediate(
    const std::function<bool(ID3D12GraphicsCommandList *)> &record) const {
  if (!device_ || !graphics_queue_ || !record) {
    return nullptr;
  }
  auto submission = std::make_unique<D3D12ImmediateSubmission>();
  submission->fence_ = std::make_unique<D3D12RHITimelineFence>(device_.Get(), 0);
  if (!submission->fence_->IsValid() ||
      FAILED(device_->CreateCommandAllocator(
          D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&submission->allocator_))) ||
      FAILED(device_->CreateCommandList(
          0, D3D12_COMMAND_LIST_TYPE_DIRECT, submission->allocator_.Get(), nullptr,
          IID_PPV_ARGS(&submission->list_)))) {
    return nullptr;
  }
  auto *list = submission->list_.Get();
  if (!record(list) || FAILED(list->Close())) {
    return nullptr;
  }
  ID3D12CommandList *lists[] = {list};
  NativeGraphicsQueue()->ExecuteCommandLists(1, lists);
  if (FAILED(NativeGraphicsQueue()->Signal(submission->fence_->NativeFence(), 1))) {
    return nullptr;
  }
  submission->submitted_ = true;
  return submission;
}

bool D3D12RHIDevice::ExecuteImmediate(
    const std::function<bool(ID3D12GraphicsCommandList *)> &record) const {
  const auto submission = SubmitImmediate(record);
  return submission && submission->Wait();
}

} // namespace leisure::d3d12_detail
