#include "vulkan_rhi_texture.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_format.h"
#include "vulkan_rhi_object.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <leisure/core/logger.h>

namespace leisure {

static bool HasUsage(RHITextureUsage usage, RHITextureUsage flag) {
  return (static_cast<uint32_t>(usage) & static_cast<uint32_t>(flag)) != 0;
}

static VkFilter ToVkFilter(RHISamplerFilter filter) {
  return (filter == RHISamplerFilter::Linear) ? VK_FILTER_LINEAR
                                              : VK_FILTER_NEAREST;
}

static VkSamplerAddressMode ToVkAddressMode(RHISamplerAddressMode mode) {
  switch (mode) {
  case RHISamplerAddressMode::Repeat:
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
  case RHISamplerAddressMode::MirroredRepeat:
    return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
  case RHISamplerAddressMode::ClampToEdge:
    return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  case RHISamplerAddressMode::ClampToBorder:
    return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  default:
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
  }
}

static VkImageUsageFlags ToVkUsage(RHITextureUsage usage) {
  VkImageUsageFlags vk_usage = 0;
  uint32_t usage_bits = static_cast<uint32_t>(usage);
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Sampled)) {
    vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::ColorAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferSrc)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferDst)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Storage)) {
    vk_usage |= VK_IMAGE_USAGE_STORAGE_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::DepthAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  }
  return vk_usage;
}

static VkImageViewType ViewTypeForTexture(bool cube, uint32_t layers) {
  if (cube && layers == 6) {
    return VK_IMAGE_VIEW_TYPE_CUBE;
  }
  return layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
}

static bool IsBlockCompressedFormat(RHIFormat format) {
  switch (format) {
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
  case RHIFormat::BC2_UNORM_BLOCK:
  case RHIFormat::BC2_SRGB_BLOCK:
  case RHIFormat::BC3_UNORM_BLOCK:
  case RHIFormat::BC3_SRGB_BLOCK:
  case RHIFormat::BC4_UNORM_BLOCK:
  case RHIFormat::BC5_UNORM_BLOCK:
  case RHIFormat::BC6H_UFLOAT_BLOCK:
  case RHIFormat::BC6H_SFLOAT_BLOCK:
  case RHIFormat::BC7_UNORM_BLOCK:
  case RHIFormat::BC7_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
  case RHIFormat::ASTC_4x4_UNORM_BLOCK:
  case RHIFormat::ASTC_4x4_SRGB_BLOCK:
    return true;
  default:
    return false;
  }
}

static size_t AlignUp(size_t value, size_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

VulkanRHITexture::VulkanRHITexture(IRHIDevice *device, uint32_t width,
                                   uint32_t height, RHIFormat format,
                                   RHITextureUsage usage, const void *data)
    : width_(width), height_(height), format_(format), usage_(usage) {

  logical_device_ = static_cast<VulkanRHIDevice *>(device)->NativeDevice();
  allocator_ = static_cast<VulkanRHIDevice *>(device)->NativeVmaAllocator();
  graphics_queue_ =
      static_cast<VulkanRHIDevice *>(device)->NativeGraphicsQueue();
  command_pool_ = static_cast<VulkanRHIDevice *>(device)->NativeCommandPool();

  VkFormat vk_format = ToVulkanFormat(format);

  // Convert RHI usage to Vulkan usage
  VkImageUsageFlags vk_usage = 0;
  uint32_t usage_bits = static_cast<uint32_t>(usage);
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Sampled)) {
    vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::ColorAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferSrc)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferDst)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Storage)) {
    vk_usage |= VK_IMAGE_USAGE_STORAGE_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::DepthAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  }

  CreateImage(vk_format, vk_usage, data);
  CreateImageView(vk_format);
  if (data) {
    states_[0] = RHITextureState::ShaderRead;
  }
}

VulkanRHITexture::VulkanRHITexture(IRHIDevice *device,
                                   const RHITextureDataDesc &desc)
    : VulkanRHITexture(device, desc, true) {}

VulkanRHITexture::VulkanRHITexture(IRHIDevice *device,
                                   const RHITextureDataDesc &desc,
                                   bool upload_subresources)
    : width_(desc.width), height_(desc.height), format_(desc.format),
      usage_(desc.usage), mip_levels_(std::max(1u, desc.mip_levels)),
      layer_count_(std::max(1u, desc.layers)),
      is_cube_map_(desc.cube_compatible && desc.layers == 6) {
  logical_device_ = static_cast<VulkanRHIDevice *>(device)->NativeDevice();
  allocator_ = static_cast<VulkanRHIDevice *>(device)->NativeVmaAllocator();
  graphics_queue_ =
      static_cast<VulkanRHIDevice *>(device)->NativeGraphicsQueue();
  command_pool_ = static_cast<VulkanRHIDevice *>(device)->NativeCommandPool();
  states_.assign(layer_count_ * mip_levels_, RHITextureState::Undefined);

  const VkFormat vk_format = ToVulkanFormat(format_);
  VkImageUsageFlags vk_usage = ToVkUsage(desc.usage);
  if (!desc.subresources.empty()) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }

  VkImageCreateInfo image_info{};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent = {width_, height_, std::max(1u, desc.depth)};
  image_info.mipLevels = mip_levels_;
  image_info.arrayLayers = layer_count_;
  image_info.format = vk_format;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = vk_usage;
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.flags = is_cube_map_ ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;

  VmaAllocationCreateInfo alloc_info{};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  if (vmaCreateImage(allocator_, &image_info, &alloc_info, &image_,
                     &allocation_, nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan texture data image ({}x{}x{}, {} mips)",
              width_, height_, layer_count_, mip_levels_);
    image_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
    return;
  }

  if (upload_subresources && !desc.subresources.empty()) {
    UploadSubresources(desc);
    states_.assign(layer_count_ * mip_levels_, RHITextureState::ShaderRead);
  }

  VkImageViewCreateInfo view_info{};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image_;
  view_info.viewType = ViewTypeForTexture(is_cube_map_, layer_count_);
  view_info.format = vk_format;
  view_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.subresourceRange.aspectMask =
      format_ == RHIFormat::D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                              : VK_IMAGE_ASPECT_COLOR_BIT;
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = mip_levels_;
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = layer_count_;
  if (vkCreateImageView(logical_device_, &view_info, nullptr, &image_view_) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan texture data image view");
    image_view_ = VK_NULL_HANDLE;
  }
}

bool VulkanRHITexture::CreateCubeImage(uint32_t face_size) {
  VkFormat vk_format = ToVulkanFormat(format_);

  VkImageUsageFlags vk_usage = 0;
  uint32_t usage_bits = static_cast<uint32_t>(usage_);
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Sampled)) {
    vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::ColorAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferSrc)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::TransferDst)) {
    vk_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Storage)) {
    vk_usage |= VK_IMAGE_USAGE_STORAGE_BIT;
  }

  // Create cube map image with 6 layers and mip levels
  VkImageCreateInfo image_info{};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent.width = face_size;
  image_info.extent.height = face_size;
  image_info.extent.depth = 1;
  image_info.mipLevels = mip_levels_;
  image_info.arrayLayers = 6;
  image_info.format = vk_format;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = vk_usage | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  if (mip_levels_ > 1) {
    image_info.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;

  VmaAllocationCreateInfo alloc_info{};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

  if (vmaCreateImage(allocator_, &image_info, &alloc_info, &image_,
                     &allocation_, nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan cube map image ({}x{}x6, {} mips)",
              face_size, face_size, mip_levels_);
    image_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
    return false;
  }

  return true;
}

void VulkanRHITexture::CreateCubeImageView() {
  const VkFormat vk_format = ToVulkanFormat(format_);
  // Create cube map image view
  VkImageViewCreateInfo view_info{};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image_;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
  view_info.format = vk_format;
  view_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = mip_levels_;
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = 6;

  if (vkCreateImageView(logical_device_, &view_info, nullptr, &image_view_) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create cube map image view");
    image_view_ = VK_NULL_HANDLE;
  }
}

VulkanRHITexture::VulkanRHITexture(IRHIDevice *device, uint32_t face_size,
                                   RHIFormat format,
                                   RHITextureUsage usage, uint32_t mip_levels,
                                   const CubeMapFaceData *faces)
    : width_(face_size), height_(face_size), format_(format), usage_(usage),
      mip_levels_(mip_levels > 0 ? mip_levels : 1), is_cube_map_(true) {
  layer_count_ = 6;

  logical_device_ = static_cast<VulkanRHIDevice *>(device)->NativeDevice();
  allocator_ = static_cast<VulkanRHIDevice *>(device)->NativeVmaAllocator();
  graphics_queue_ =
      static_cast<VulkanRHIDevice *>(device)->NativeGraphicsQueue();
  command_pool_ = static_cast<VulkanRHIDevice *>(device)->NativeCommandPool();

  if (!CreateCubeImage(face_size)) {
    return;
  }

  // Upload face data if provided
  if (faces) {
    UploadCubeFaces(faces);
    states_.assign(layer_count_ * mip_levels_, RHITextureState::ShaderRead);
  } else {
    states_.assign(layer_count_ * mip_levels_, RHITextureState::Undefined);
  }

  CreateCubeImageView();
}


bool VulkanRHITexture::CreateArrayImage() {
  const VkFormat vk_format = ToVulkanFormat(format_);
  VkImageUsageFlags vk_usage = 0;
  const uint32_t usage_bits = static_cast<uint32_t>(usage_);
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Sampled)) {
    vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::Storage)) {
    vk_usage |= VK_IMAGE_USAGE_STORAGE_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::ColorAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  if (usage_bits & static_cast<uint32_t>(RHITextureUsage::DepthAttachment)) {
    vk_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  }

  VkImageCreateInfo image_info{};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent = {width_, height_, 1};
  image_info.mipLevels = 1;
  image_info.arrayLayers = layer_count_;
  image_info.format = vk_format;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = vk_usage;
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo alloc_info{};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  if (vmaCreateImage(allocator_, &image_info, &alloc_info, &image_,
                     &allocation_, nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan texture array ({}x{}x{})", width_,
              height_, layer_count_);
    return false;
  }

  return true;
}

void VulkanRHITexture::CreateArrayImageViews() {
  const VkFormat vk_format = ToVulkanFormat(format_);
  const bool is_depth = format_ == RHIFormat::D32_SFLOAT;
  const VkImageAspectFlags aspect =
      is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
  VkImageViewCreateInfo view_info{};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image_;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  view_info.format = vk_format;
  view_info.subresourceRange.aspectMask = aspect;
  view_info.subresourceRange.levelCount = 1;
  view_info.subresourceRange.layerCount = layer_count_;
  if (vkCreateImageView(logical_device_, &view_info, nullptr, &image_view_) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan texture array view");
    return;
  }

  layer_views_.resize(layer_count_, VK_NULL_HANDLE);
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.subresourceRange.layerCount = 1;
  for (uint32_t layer = 0; layer < layer_count_; ++layer) {
    view_info.subresourceRange.baseArrayLayer = layer;
    if (vkCreateImageView(logical_device_, &view_info, nullptr,
                          &layer_views_[layer]) != VK_SUCCESS) {
      LOG_ERROR("Failed to create texture array layer view {}", layer);
    }
  }
}

VulkanRHITexture::VulkanRHITexture(IRHIDevice *device, uint32_t width,
                                   uint32_t height, uint32_t layers,
                                   RHIFormat format,
                                   RHITextureUsage usage)
    : width_(width), height_(height), format_(format), usage_(usage),
      layer_count_(std::max(1u, layers)) {
  states_.assign(layer_count_ * mip_levels_, RHITextureState::Undefined);
  logical_device_ = static_cast<VulkanRHIDevice *>(device)->NativeDevice();
  allocator_ = static_cast<VulkanRHIDevice *>(device)->NativeVmaAllocator();
  graphics_queue_ =
      static_cast<VulkanRHIDevice *>(device)->NativeGraphicsQueue();
  command_pool_ = static_cast<VulkanRHIDevice *>(device)->NativeCommandPool();

  if (!CreateArrayImage()) {
    return;
  }

  CreateArrayImageViews();
}


VulkanRHITexture::~VulkanRHITexture() {
  for (VkImageView view : layer_views_) {
    if (view != VK_NULL_HANDLE) {
      vkDestroyImageView(logical_device_, view, nullptr);
    }
  }
  layer_views_.clear();
  if (image_view_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
    vkDestroyImageView(logical_device_, image_view_, nullptr);
    image_view_ = VK_NULL_HANDLE;
  }
  if (image_ != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
    vmaDestroyImage(allocator_, image_, allocation_);
    image_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
  }
}

RHITextureState VulkanRHITexture::GetState(uint32_t layer,
                                           uint32_t mip_level) const {
  const size_t index = static_cast<size_t>(layer) * mip_levels_ + mip_level;
  return index < states_.size() ? states_[index] : RHITextureState::Undefined;
}

void VulkanRHITexture::SetState(RHITextureState state, uint32_t layer,
                                uint32_t mip_level) {
  const size_t index = static_cast<size_t>(layer) * mip_levels_ + mip_level;
  if (index < states_.size()) {
    states_[index] = state;
  }
}

void VulkanRHITexture::CreateImage(VkFormat vk_format,
                                   VkImageUsageFlags vk_usage,
                                   const void *data) {
  VkImageCreateInfo image_info{};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent.width = width_;
  image_info.extent.height = height_;
  image_info.extent.depth = 1;
  image_info.mipLevels = 1;
  image_info.arrayLayers = 1;
  image_info.format = vk_format;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = vk_usage;
  if (data) {
    image_info.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;

  VmaAllocationCreateInfo alloc_info{};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

  if (vmaCreateImage(allocator_, &image_info, &alloc_info, &image_,
                     &allocation_, nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create Vulkan image ({}x{})", width_, height_);
    image_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
    return;
  }

  if (data) {
    UploadData(data);
  }
}

static size_t BytesPerPixel(RHIFormat format) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return 1;
  case RHIFormat::R8G8B8A8_UNORM:
    return 4;
  case RHIFormat::R8G8B8A8_SRGB:
    return 4;
  case RHIFormat::B8G8R8A8_UNORM:
    return 4;
  case RHIFormat::B8G8R8A8_SRGB:
    return 4;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return 8;
  case RHIFormat::R16G16_SFLOAT:
    return 4;
  case RHIFormat::R32_SFLOAT:
    return 4;
  case RHIFormat::R32G32_SFLOAT:
    return 8;
  case RHIFormat::R32G32B32A32_SFLOAT:
    return 16;
  default:
    return 4;
  }
}

static VkImageLayout LayoutForState(RHITextureState state, bool depth) {
  switch (state) {
  case RHITextureState::ShaderRead:
    return depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                 : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  case RHITextureState::ShaderWrite:
    return VK_IMAGE_LAYOUT_GENERAL;
  case RHITextureState::ColorAttachment:
    return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  case RHITextureState::DepthRead:
    return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  case RHITextureState::DepthWrite:
    return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
  case RHITextureState::CopySource:
    return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  case RHITextureState::CopyDestination:
    return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  case RHITextureState::Present:
    return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  case RHITextureState::Undefined:
  default:
    return VK_IMAGE_LAYOUT_UNDEFINED;
  }
}

static VkAccessFlags AccessForState(RHITextureState state) {
  switch (state) {
  case RHITextureState::ShaderRead:
    return VK_ACCESS_SHADER_READ_BIT;
  case RHITextureState::ShaderWrite:
    return VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
  case RHITextureState::ColorAttachment:
    return VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  case RHITextureState::DepthRead:
    return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
           VK_ACCESS_SHADER_READ_BIT;
  case RHITextureState::DepthWrite:
    return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  case RHITextureState::CopySource:
    return VK_ACCESS_TRANSFER_READ_BIT;
  case RHITextureState::CopyDestination:
    return VK_ACCESS_TRANSFER_WRITE_BIT;
  case RHITextureState::Present:
    return 0;
  case RHITextureState::Undefined:
  default:
    return 0;
  }
}

static VkPipelineStageFlags StageForState(RHITextureState state) {
  switch (state) {
  case RHITextureState::ShaderRead:
  case RHITextureState::ShaderWrite:
    return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
  case RHITextureState::ColorAttachment:
    return VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  case RHITextureState::DepthRead:
    return VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
           VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
           VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  case RHITextureState::DepthWrite:
    return VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
           VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  case RHITextureState::CopySource:
  case RHITextureState::CopyDestination:
    return VK_PIPELINE_STAGE_TRANSFER_BIT;
  case RHITextureState::Present:
    return VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  case RHITextureState::Undefined:
  default:
    return VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
  }
}

bool VulkanRHITexture::CopyTextureToStagingBuffer(
    VkBuffer staging_buffer, uint32_t mip_level, uint32_t layer,
    uint32_t mip_width, uint32_t mip_height, uint32_t row_bytes,
    size_t bytes_per_pixel, RHITextureState source_state) const {
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;
  VkCommandBufferAllocateInfo cmd_alloc_info{};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool_;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  bool ok = vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info,
                                     &command_buffer) == VK_SUCCESS;
  if (!ok) {
    LOG_ERROR("Failed to allocate command buffer for texture readback");
  }

  const bool depth = format_ == RHIFormat::D32_SFLOAT;
  const VkImageAspectFlags aspect =
      depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
  const VkImageLayout old_layout = LayoutForState(source_state, depth);

  if (ok) {
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    ok = vkBeginCommandBuffer(command_buffer, &begin_info) == VK_SUCCESS;
    if (!ok) {
      LOG_ERROR("Failed to begin texture readback command buffer");
    }
  }

  if (ok) {
    VkImageMemoryBarrier to_transfer{};
    to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_transfer.srcAccessMask = AccessForState(source_state);
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_transfer.oldLayout = old_layout;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.image = image_;
    to_transfer.subresourceRange.aspectMask = aspect;
    to_transfer.subresourceRange.baseMipLevel = mip_level;
    to_transfer.subresourceRange.levelCount = 1;
    to_transfer.subresourceRange.baseArrayLayer = layer;
    to_transfer.subresourceRange.layerCount = 1;

    vkCmdPipelineBarrier(command_buffer, StageForState(source_state),
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &to_transfer);

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = static_cast<uint32_t>(row_bytes / bytes_per_pixel);
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = aspect;
    region.imageSubresource.mipLevel = mip_level;
    region.imageSubresource.baseArrayLayer = layer;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {mip_width, mip_height, 1};

    vkCmdCopyImageToBuffer(command_buffer, image_,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging_buffer,
                           1, &region);

    VkImageMemoryBarrier restore = to_transfer;
    restore.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    restore.dstAccessMask = AccessForState(source_state);
    restore.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    restore.newLayout = old_layout;

    vkCmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         StageForState(source_state), 0, 0, nullptr, 0, nullptr,
                         1, &restore);

    ok = vkEndCommandBuffer(command_buffer) == VK_SUCCESS;
    if (!ok) {
      LOG_ERROR("Failed to end texture readback command buffer");
    }
  }

  if (ok) {
    VkSubmitInfo submit_info{};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &command_buffer;
    ok = vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE) ==
         VK_SUCCESS;
    if (!ok) {
      LOG_ERROR("Failed to submit texture readback copy");
    } else if (vkQueueWaitIdle(graphics_queue_) != VK_SUCCESS) {
      LOG_ERROR("Texture readback queue did not become idle");
      ok = false;
    }
  }
  if (command_buffer != VK_NULL_HANDLE) {
    vkFreeCommandBuffers(logical_device_, command_pool_, 1, &command_buffer);
  }
  return ok;
}

bool VulkanRHITexture::ReadStagingBuffer(
    void *out_data, size_t required_size,
    VmaAllocation staging_allocation) const {
  bool ok = true;
  void *mapped = nullptr;
  ok = vmaMapMemory(allocator_, staging_allocation, &mapped) == VK_SUCCESS;
  if (!ok) {
    LOG_ERROR("Failed to map texture readback staging buffer");
  } else {
    ok = vmaInvalidateAllocation(allocator_, staging_allocation, 0,
                                  static_cast<VkDeviceSize>(required_size)) == VK_SUCCESS;
    if (ok)
      std::memcpy(out_data, mapped, required_size);
    else
      LOG_ERROR("Failed to invalidate texture readback staging buffer");
    vmaUnmapMemory(allocator_, staging_allocation);
  }
  return ok;
}

bool VulkanRHITexture::ReadData(void *out_data, size_t data_size,
                                size_t row_bytes, uint32_t layer,
                                uint32_t mip_level) const {
  if (!out_data || image_ == VK_NULL_HANDLE || layer >= layer_count_ ||
      mip_level >= mip_levels_) {
    return false;
  }
  if (!HasUsage(usage_, RHITextureUsage::TransferSrc) ||
      IsBlockCompressedFormat(format_)) {
    return false;
  }
  const RHITextureState source_state = GetState(layer);
  if (source_state == RHITextureState::Undefined) {
    return false;
  }

  const uint32_t mip_width = std::max(1u, width_ >> mip_level);
  const uint32_t mip_height = std::max(1u, height_ >> mip_level);
  const size_t bytes_per_pixel = BytesPerPixel(format_);
  const size_t tight_row_bytes =
      static_cast<size_t>(mip_width) * bytes_per_pixel;
  if (row_bytes == 0) {
    row_bytes = tight_row_bytes;
  }
  if (row_bytes < tight_row_bytes || row_bytes % bytes_per_pixel != 0) {
    return false;
  }
  const size_t required_size = row_bytes * static_cast<size_t>(mip_height);
  if (data_size < required_size) {
    return false;
  }

  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;
  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = static_cast<VkDeviceSize>(required_size);
  buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo alloc_info{};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
  alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;

  if (vmaCreateBuffer(allocator_, &buffer_info, &alloc_info, &staging_buffer,
                      &staging_allocation, nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create staging buffer for texture readback");
    return false;
  }

  bool ok = CopyTextureToStagingBuffer(
      staging_buffer, mip_level, layer, mip_width, mip_height, row_bytes,
      bytes_per_pixel, source_state);
  if (ok) {
    ok = ReadStagingBuffer(out_data, required_size, staging_allocation);
  }
  vmaDestroyBuffer(allocator_, staging_buffer, staging_allocation);
  return ok;
}


void VulkanRHITexture::UploadData(const void *data) {
  if (!data || image_ == VK_NULL_HANDLE)
    return;

  size_t image_size =
      static_cast<size_t>(width_) * height_ * BytesPerPixel(format_);

  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;
  if (!CreateTextureStagingBuffer(data, image_size, &staging_buffer,
                                  &staging_allocation)) {
    return;
  }

  // Create temporary command buffer for copy
  VkCommandBufferAllocateInfo cmd_alloc_info{};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool_;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  VkCommandBuffer cmd_buffer;
  vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info, &cmd_buffer);

  VkCommandBufferBeginInfo begin_info{};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

  vkBeginCommandBuffer(cmd_buffer, &begin_info);

  RecordTextureUploadCommands(cmd_buffer, staging_buffer);


  // Submit
  VkSubmitInfo submit_info{};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd_buffer;

  vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE);
  vkQueueWaitIdle(graphics_queue_);

  vkFreeCommandBuffers(logical_device_, command_pool_, 1, &cmd_buffer);

  // Destroy staging buffer
  vmaDestroyBuffer(allocator_, staging_buffer, staging_allocation);
}
bool VulkanRHITexture::CreateTextureStagingBuffer(
    const void *data, size_t image_size, VkBuffer *out_buffer,
    VmaAllocation *out_allocation) {
  // Create staging buffer
  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;

  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = image_size;
  buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo staging_alloc_info{};
  staging_alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
  staging_alloc_info.flags =
      VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

  if (vmaCreateBuffer(allocator_, &buffer_info, &staging_alloc_info,
                      &staging_buffer, &staging_allocation,
                      nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create staging buffer for texture upload");
    return false;
  }

  // Copy data to staging buffer
  void *mapped_data;
  if (vmaMapMemory(allocator_, staging_allocation, &mapped_data) ==
      VK_SUCCESS) {
    std::memcpy(mapped_data, data, image_size);
    vmaUnmapMemory(allocator_, staging_allocation);
  }

  *out_buffer = staging_buffer;
  *out_allocation = staging_allocation;
  return true;
}

void VulkanRHITexture::RecordTextureUploadCommands(
    VkCommandBuffer cmd_buffer, VkBuffer staging_buffer) const {
  // Transition image to TRANSFER_DST_OPTIMAL
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image_;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = 1;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 1;
  barrier.srcAccessMask = 0;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  // Copy buffer to image
  VkBufferImageCopy region{};
  region.bufferOffset = 0;
  region.bufferRowLength = 0;
  region.bufferImageHeight = 0;
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.mipLevel = 0;
  region.imageSubresource.baseArrayLayer = 0;
  region.imageSubresource.layerCount = 1;
  region.imageOffset = {0, 0, 0};
  region.imageExtent = {width_, height_, 1};

  vkCmdCopyBufferToImage(cmd_buffer, staging_buffer, image_,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

  // Transition image to SHADER_READ_ONLY_OPTIMAL
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  vkEndCommandBuffer(cmd_buffer);
}

namespace {

bool PackTextureSubresources(const RHITextureDataDesc &desc,
                             uint32_t mip_levels, uint32_t layer_count,
                             std::vector<PackedSubresource> *packed,
                             size_t *total_size) {
  packed->reserve(desc.subresources.size());
  for (const RHITextureSubresourceData &subresource : desc.subresources) {
    if (!subresource.data || subresource.data_size == 0 ||
        subresource.mip_level >= mip_levels ||
        subresource.array_layer >= layer_count) {
      continue;
    }
    *total_size = AlignUp(*total_size, 4);
    packed->push_back({&subresource, *total_size});
    *total_size += subresource.data_size;
  }
  return !packed->empty() && *total_size != 0;
}

void CopyPackedSubresources(VmaAllocator allocator, VmaAllocation allocation,
                            const std::vector<PackedSubresource> &packed) {
  void *mapped_data = nullptr;
  if (vmaMapMemory(allocator, allocation, &mapped_data) == VK_SUCCESS) {
    uint8_t *dst = static_cast<uint8_t *>(mapped_data);
    for (const PackedSubresource &item : packed) {
      std::memcpy(dst + item.offset, item.source->data,
                  item.source->data_size);
    }
    vmaUnmapMemory(allocator, allocation);
  }
}

void RecordSubresourceCopies(VkCommandBuffer cmd_buffer, VkImage image,
                             VkBuffer staging_buffer, uint32_t mip_levels,
                             uint32_t layer_count,
                             const std::vector<PackedSubresource> &packed) {
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = mip_levels;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = layer_count;
  barrier.srcAccessMask = 0;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  std::vector<VkBufferImageCopy> regions;
  regions.reserve(packed.size());
  for (const PackedSubresource &item : packed) {
    const RHITextureSubresourceData &source = *item.source;
    VkBufferImageCopy region{};
    region.bufferOffset = item.offset;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = source.mip_level;
    region.imageSubresource.baseArrayLayer = source.array_layer;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {
        std::max(1u, source.width),
        std::max(1u, source.height),
        std::max(1u, source.depth),
    };
    regions.push_back(region);
  }

  vkCmdCopyBufferToImage(cmd_buffer, staging_buffer, image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         static_cast<uint32_t>(regions.size()), regions.data());

  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);
}

}  // namespace

bool VulkanRHITexture::CreateSubresourceStagingBuffer(
    size_t total_size, VkBuffer *out_buffer,
    VmaAllocation *out_allocation) {
  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;
  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = total_size;
  buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo staging_alloc_info{};
  staging_alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
  staging_alloc_info.flags =
      VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

  if (vmaCreateBuffer(allocator_, &buffer_info, &staging_alloc_info,
                      &staging_buffer, &staging_allocation,
                      nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create staging buffer for texture subresources");
    return false;
  }
  *out_buffer = staging_buffer;
  *out_allocation = staging_allocation;
  return true;
}

void VulkanRHITexture::SubmitSubresourceUpload(
    VkBuffer staging_buffer, VmaAllocation staging_allocation,
    const std::vector<PackedSubresource> &packed) {
  VkCommandBufferAllocateInfo cmd_alloc_info{};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool_;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  VkCommandBuffer cmd_buffer = VK_NULL_HANDLE;
  vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info, &cmd_buffer);

  VkCommandBufferBeginInfo begin_info{};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd_buffer, &begin_info);

  RecordSubresourceCopies(cmd_buffer, image_, staging_buffer, mip_levels_,
                          layer_count_, packed);

  vkEndCommandBuffer(cmd_buffer);

  VkSubmitInfo submit_info{};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd_buffer;
  vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE);
  vkQueueWaitIdle(graphics_queue_);

  vkFreeCommandBuffers(logical_device_, command_pool_, 1, &cmd_buffer);
  vmaDestroyBuffer(allocator_, staging_buffer, staging_allocation);
}

void VulkanRHITexture::UploadSubresources(const RHITextureDataDesc &desc) {
  if (image_ == VK_NULL_HANDLE || desc.subresources.empty()) {
    return;
  }

  std::vector<PackedSubresource> packed;
  size_t total_size = 0;
  if (!PackTextureSubresources(desc, mip_levels_, layer_count_, &packed,
                               &total_size)) {
    return;
  }

  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;
  if (!CreateSubresourceStagingBuffer(total_size, &staging_buffer,
                                      &staging_allocation)) {
    return;
  }

  CopyPackedSubresources(allocator_, staging_allocation, packed);
  SubmitSubresourceUpload(staging_buffer, staging_allocation, packed);
}

void VulkanRHITexture::CreateImageView(VkFormat vk_format) {
  VkImageViewCreateInfo view_info{};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image_;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = vk_format;
  view_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.subresourceRange.aspectMask =
      format_ == RHIFormat::D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                              : VK_IMAGE_ASPECT_COLOR_BIT;
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = 1;
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = 1;

  if (vkCreateImageView(logical_device_, &view_info, nullptr, &image_view_) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create image view");
    image_view_ = VK_NULL_HANDLE;
  }
}

void VulkanRHITexture::UploadCubeFaces(const CubeMapFaceData *faces) {
  if (!faces || image_ == VK_NULL_HANDLE)
    return;

  size_t bytes_per_pixel = BytesPerPixel(format_);
  size_t face_size_bytes =
      static_cast<size_t>(width_) * height_ * bytes_per_pixel;
  size_t total_size = face_size_bytes * 6;

  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;
  if (!CreateCubeStagingBuffer(faces, face_size_bytes, total_size,
                               &staging_buffer, &staging_allocation)) {
    return;
  }

  // Create command buffer for copy
  VkCommandBufferAllocateInfo cmd_alloc_info{};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool_;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  VkCommandBuffer cmd_buffer;
  vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info, &cmd_buffer);

  VkCommandBufferBeginInfo begin_info{};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

  vkBeginCommandBuffer(cmd_buffer, &begin_info);

  RecordCubeUploadCommands(cmd_buffer, staging_buffer, face_size_bytes);


  // Submit
  VkSubmitInfo submit_info{};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd_buffer;

  vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE);
  vkQueueWaitIdle(graphics_queue_);

  vkFreeCommandBuffers(logical_device_, command_pool_, 1, &cmd_buffer);

  // Destroy staging buffer
  vmaDestroyBuffer(allocator_, staging_buffer, staging_allocation);
}
bool VulkanRHITexture::CreateCubeStagingBuffer(
    const CubeMapFaceData *faces, size_t face_size_bytes, size_t total_size,
    VkBuffer *out_buffer, VmaAllocation *out_allocation) {
  const size_t bytes_per_pixel = BytesPerPixel(format_);
  // Create staging buffer
  VkBuffer staging_buffer = VK_NULL_HANDLE;
  VmaAllocation staging_allocation = VK_NULL_HANDLE;

  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = total_size;
  buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo staging_alloc_info{};
  staging_alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
  staging_alloc_info.flags =
      VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

  if (vmaCreateBuffer(allocator_, &buffer_info, &staging_alloc_info,
                      &staging_buffer, &staging_allocation,
                      nullptr) != VK_SUCCESS) {
    LOG_ERROR("Failed to create staging buffer for cube map upload");
    return false;
  }

  // Copy face data to staging buffer
  void *mapped_data;
  if (vmaMapMemory(allocator_, staging_allocation, &mapped_data) ==
      VK_SUCCESS) {
    uint8_t *dst = static_cast<uint8_t *>(mapped_data);
    for (int face = 0; face < 6; ++face) {
      if (faces[face].data) {
        size_t face_data_size = static_cast<size_t>(faces[face].width) *
                                faces[face].height * bytes_per_pixel;
        std::memcpy(dst + face * face_size_bytes, faces[face].data,
                    face_data_size);
      } else {
        std::memset(dst + face * face_size_bytes, 0, face_size_bytes);
      }
    }
    vmaUnmapMemory(allocator_, staging_allocation);
  }

  *out_buffer = staging_buffer;
  *out_allocation = staging_allocation;
  return true;
}

void VulkanRHITexture::RecordCubeUploadCommands(
    VkCommandBuffer cmd_buffer, VkBuffer staging_buffer,
    size_t face_size_bytes) const {
  // Transition image to TRANSFER_DST_OPTIMAL for all layers and mips
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image_;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = mip_levels_;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 6;
  barrier.srcAccessMask = 0;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  // Copy each face to the corresponding array layer
  VkBufferImageCopy regions[6];
  for (int face = 0; face < 6; ++face) {
    regions[face] = {};
    regions[face].bufferOffset = face * face_size_bytes;
    regions[face].bufferRowLength = 0;
    regions[face].bufferImageHeight = 0;
    regions[face].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    regions[face].imageSubresource.mipLevel = 0;
    regions[face].imageSubresource.baseArrayLayer = static_cast<uint32_t>(face);
    regions[face].imageSubresource.layerCount = 1;
    regions[face].imageOffset = {0, 0, 0};
    regions[face].imageExtent = {width_, height_, 1};
  }

  vkCmdCopyBufferToImage(cmd_buffer, staging_buffer, image_,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 6, regions);

  // Transition to SHADER_READ_ONLY_OPTIMAL
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  vkEndCommandBuffer(cmd_buffer);
}

void VulkanRHITexture::RecordMipmapBlit(
  VkCommandBuffer cmd_buffer, VkImageMemoryBarrier &barrier,
  uint32_t mip_level, int32_t mip_width, int32_t mip_height) {
  // Transition the previous level to TRANSFER_SRC_OPTIMAL
  barrier.subresourceRange.baseMipLevel = mip_level - 1;
  barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);

  // Blit from level mip_level - 1 to mip_level
  VkImageBlit blit{};
  blit.srcOffsets[0] = {0, 0, 0};
  blit.srcOffsets[1] = {mip_width, mip_height, 1};
  blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  blit.srcSubresource.mipLevel = mip_level - 1;
  blit.srcSubresource.baseArrayLayer = 0;
  blit.srcSubresource.layerCount = 6;
  blit.dstOffsets[0] = {0, 0, 0};
  blit.dstOffsets[1] = {mip_width > 1 ? mip_width / 2 : 1,
                        mip_height > 1 ? mip_height / 2 : 1, 1};
  blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  blit.dstSubresource.mipLevel = mip_level;
  blit.dstSubresource.baseArrayLayer = 0;
  blit.dstSubresource.layerCount = 6;

  vkCmdBlitImage(cmd_buffer, image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                 VK_FILTER_LINEAR);

  // Transition the previous level back to SHADER_READ_ONLY_OPTIMAL
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr,
                       0, nullptr, 1, &barrier);

}
void VulkanRHITexture::RecordFinalMipLayoutTransition(
    VkCommandBuffer cmd_buffer, VkImageMemoryBarrier &barrier) {
  // Transition last mip level from TRANSFER_DST_OPTIMAL to
  // SHADER_READ_ONLY_OPTIMAL
  barrier.subresourceRange.baseMipLevel = mip_levels_ - 1;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  vkCmdPipelineBarrier(cmd_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);
}

void VulkanRHITexture::RecordMipmapBlits(VkCommandBuffer cmd_buffer) {
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image_;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.levelCount = 1;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 6;

  int32_t mip_width = static_cast<int32_t>(width_);
  int32_t mip_height = static_cast<int32_t>(height_);

  for (uint32_t mip_level = 1; mip_level < mip_levels_; ++mip_level) {
    RecordMipmapBlit(cmd_buffer, barrier, mip_level, mip_width, mip_height);
    if (mip_width > 1)
      mip_width /= 2;
    if (mip_height > 1)
      mip_height /= 2;
  }

  RecordFinalMipLayoutTransition(cmd_buffer, barrier);
}

void VulkanRHITexture::GenerateMipmaps() {
  if (mip_levels_ <= 1 || image_ == VK_NULL_HANDLE)
    return;

  VkCommandBufferAllocateInfo cmd_alloc_info{};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool_;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  VkCommandBuffer cmd_buffer;
  vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info, &cmd_buffer);

  VkCommandBufferBeginInfo begin_info{};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

  vkBeginCommandBuffer(cmd_buffer, &begin_info);

  RecordMipmapBlits(cmd_buffer);

  vkEndCommandBuffer(cmd_buffer);

  VkSubmitInfo submit_info{};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd_buffer;

  vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE);
  vkQueueWaitIdle(graphics_queue_);

  vkFreeCommandBuffers(logical_device_, command_pool_, 1, &cmd_buffer);

  LOG_DEBUG("Generated {} mip levels for cube map ({}x{})", mip_levels_, width_,
            height_);
}

namespace {

class VulkanTextureUpload final : public IRHITextureUpload {
public:
  VulkanTextureUpload(VulkanRHIDevice *device,
                      const RHITextureDataDesc &desc)
      : device_(device), logical_device_(device ? device->NativeDevice()
                                               : VK_NULL_HANDLE),
        allocator_(device ? device->NativeVmaAllocator() : VK_NULL_HANDLE) {
    Initialize(desc);
  }

  ~VulkanTextureUpload() override {
    if (status_ == RHITextureUploadStatus::InProgress &&
        logical_device_ != VK_NULL_HANDLE && fence_ != VK_NULL_HANDLE) {
      const VkResult wait_result =
          vkWaitForFences(logical_device_, 1, &fence_, VK_TRUE, UINT64_MAX);
      if (wait_result != VK_SUCCESS) {
        LOG_ERROR("Failed to wait for abandoned Vulkan texture upload: {}",
                  static_cast<int>(wait_result));
      }
    }
    ReleaseTemporaryResources();
  }

  RHITextureUploadStatus Poll() override {
    if (status_ != RHITextureUploadStatus::InProgress) {
      return status_;
    }
    const VkResult result = vkGetFenceStatus(logical_device_, fence_);
    if (result == VK_NOT_READY) {
      return status_;
    }
    if (result != VK_SUCCESS) {
      LOG_ERROR("Failed to query Vulkan texture upload fence: {}",
                static_cast<int>(result));
      status_ = RHITextureUploadStatus::Failed;
      ReleaseTemporaryResources();
      texture_.reset();
      return status_;
    }

    for (uint32_t layer = 0; layer < texture_->GetLayerCount(); ++layer) {
      for (uint32_t mip = 0; mip < texture_->GetMipLevels(); ++mip) {
        texture_->SetState(RHITextureState::ShaderRead, layer, mip);
      }
    }
    status_ = RHITextureUploadStatus::Complete;
    ReleaseTemporaryResources();
    return status_;
  }

  std::unique_ptr<IRHITexture> TakeTexture() override {
    if (status_ != RHITextureUploadStatus::Complete) {
      return nullptr;
    }
    return std::move(texture_);
  }

private:
  struct PackedSubresource {
    const RHITextureSubresourceData *source = nullptr;
    size_t offset = 0;
  };

  void Fail([[maybe_unused]] const char *message,
            VkResult result = VK_SUCCESS) {
    if (result == VK_SUCCESS) {
      LOG_ERROR("{}", message);
    } else {
      LOG_ERROR("{}: {}", message, static_cast<int>(result));
    }
    status_ = RHITextureUploadStatus::Failed;
    ReleaseTemporaryResources();
    texture_.reset();
  }

  bool PackUploadSubresources(const RHITextureDataDesc &desc,
                              std::vector<PackedSubresource> *packed,
                              size_t *total_size) {
    packed->clear();
    packed->reserve(desc.subresources.size());
    *total_size = 0;
    for (const RHITextureSubresourceData &subresource : desc.subresources) {
      if (!subresource.data || subresource.data_size == 0 ||
          subresource.mip_level >= texture_->GetMipLevels() ||
          subresource.array_layer >= texture_->GetLayerCount()) {
        continue;
      }
      *total_size = AlignUp(*total_size, 4);
      if (subresource.data_size >
          std::numeric_limits<size_t>::max() - *total_size) {
        Fail("Vulkan texture upload staging size overflow");
        return false;
      }
      packed->push_back({&subresource, *total_size});
      *total_size += subresource.data_size;
    }
    if (packed->empty() || *total_size == 0) {
      Fail("Vulkan texture upload contains no valid subresources");
      return false;
    }

    return true;
  }

  bool CreateUploadStagingBuffer(
      const std::vector<PackedSubresource> &packed, size_t total_size) {
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = static_cast<VkDeviceSize>(total_size);
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    allocation_info.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    VkResult result = vmaCreateBuffer(
        allocator_, &buffer_info, &allocation_info, &staging_buffer_,
        &staging_allocation_, nullptr);
    if (result != VK_SUCCESS) {
      Fail("Failed to create Vulkan asynchronous texture staging buffer",
           result);
      return false;
    }

    void *mapped_data = nullptr;
    result = vmaMapMemory(allocator_, staging_allocation_, &mapped_data);
    if (result != VK_SUCCESS) {
      Fail("Failed to map Vulkan asynchronous texture staging buffer",
           result);
      return false;
    }
    uint8_t *destination = static_cast<uint8_t *>(mapped_data);
    for (const PackedSubresource &item : packed) {
      std::memcpy(destination + item.offset, item.source->data,
                  item.source->data_size);
    }
    result = vmaFlushAllocation(allocator_, staging_allocation_, 0,
                                static_cast<VkDeviceSize>(total_size));
    vmaUnmapMemory(allocator_, staging_allocation_);
    if (result != VK_SUCCESS) {
      Fail("Failed to flush Vulkan asynchronous texture staging buffer",
           result);
      return false;
    }

    return true;
  }

  bool CreateUploadCommandBuffer() {
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = device_->NativeGraphicsQueueFamilyIndex();
    VkResult result = vkCreateCommandPool(logical_device_, &pool_info, nullptr,
                                          &command_pool_);
    if (result != VK_SUCCESS) {
      Fail("Failed to create Vulkan texture upload command pool", result);
      return false;
    }

    VkCommandBufferAllocateInfo allocate_info{};
    allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate_info.commandPool = command_pool_;
    allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate_info.commandBufferCount = 1;
    result = vkAllocateCommandBuffers(logical_device_, &allocate_info,
                                      &command_buffer_);
    if (result != VK_SUCCESS) {
      Fail("Failed to allocate Vulkan texture upload command buffer", result);
      return false;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(command_buffer_, &begin_info);
    if (result != VK_SUCCESS) {
      Fail("Failed to begin Vulkan texture upload command buffer", result);
      return false;
    }

    return true;
  }

  void RecordUploadCopyCommands(const RHITextureDataDesc &desc,
                                const std::vector<PackedSubresource> &packed) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture_->NativeImage();
    const VkImageAspectFlags aspect =
        desc.format == RHIFormat::D32_SFLOAT
            ? VK_IMAGE_ASPECT_DEPTH_BIT
            : VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = texture_->GetMipLevels();
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = texture_->GetLayerCount();
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &barrier);

    std::vector<VkBufferImageCopy> regions;
    regions.reserve(packed.size());
    for (const PackedSubresource &item : packed) {
      const RHITextureSubresourceData &source = *item.source;
      VkBufferImageCopy region{};
      region.bufferOffset = static_cast<VkDeviceSize>(item.offset);
      region.imageSubresource.aspectMask = aspect;
      region.imageSubresource.mipLevel = source.mip_level;
      region.imageSubresource.baseArrayLayer = source.array_layer;
      region.imageSubresource.layerCount = 1;
      region.imageExtent = {
          std::max(1u, source.width),
          std::max(1u, source.height),
          std::max(1u, source.depth),
      };
      regions.push_back(region);
    }
    vkCmdCopyBufferToImage(
        command_buffer_, staging_buffer_, texture_->NativeImage(),
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        static_cast<uint32_t>(regions.size()), regions.data());

    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &barrier);

  }

  void Initialize(const RHITextureDataDesc &desc) {
    if (!device_ || logical_device_ == VK_NULL_HANDLE || !allocator_) {
      Fail("Cannot begin Vulkan texture upload without an initialized device");
      return;
    }

    texture_ = std::make_unique<VulkanRHITexture>(device_, desc, false);
    if (!texture_ || !texture_->IsValid()) {
      Fail("Failed to create destination image for Vulkan texture upload");
      return;
    }
    if (desc.subresources.empty()) {
      status_ = RHITextureUploadStatus::Complete;
      return;
    }

    std::vector<PackedSubresource> packed;
    size_t total_size = 0;
    if (!PackUploadSubresources(desc, &packed, &total_size)) {
      return;
    }
    if (!CreateUploadStagingBuffer(packed, total_size) ||
        !CreateUploadCommandBuffer()) {
      return;
    }
    RecordUploadCopyCommands(desc, packed);

    VkResult result = vkEndCommandBuffer(command_buffer_);
    if (result != VK_SUCCESS) {
      Fail("Failed to end Vulkan texture upload command buffer", result);
      return;
    }

    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    result = vkCreateFence(logical_device_, &fence_info, nullptr, &fence_);
    if (result != VK_SUCCESS) {
      Fail("Failed to create Vulkan texture upload fence", result);
      return;
    }

    VkSubmitInfo submit_info{};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &command_buffer_;
    result = device_->SubmitGraphics(submit_info, fence_);
    if (result != VK_SUCCESS) {
      Fail("Failed to submit Vulkan asynchronous texture upload", result);
      return;
    }
    status_ = RHITextureUploadStatus::InProgress;
  }

  void ReleaseTemporaryResources() {
    if (fence_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
      vkDestroyFence(logical_device_, fence_, nullptr);
      fence_ = VK_NULL_HANDLE;
    }
    if (command_pool_ != VK_NULL_HANDLE &&
        logical_device_ != VK_NULL_HANDLE) {
      vkDestroyCommandPool(logical_device_, command_pool_, nullptr);
      command_pool_ = VK_NULL_HANDLE;
      command_buffer_ = VK_NULL_HANDLE;
    }
    if (staging_buffer_ != VK_NULL_HANDLE && allocator_) {
      vmaDestroyBuffer(allocator_, staging_buffer_, staging_allocation_);
      staging_buffer_ = VK_NULL_HANDLE;
      staging_allocation_ = VK_NULL_HANDLE;
    }
  }

  VulkanRHIDevice *device_ = nullptr;
  VkDevice logical_device_ = VK_NULL_HANDLE;
  VmaAllocator allocator_ = VK_NULL_HANDLE;
  std::unique_ptr<VulkanRHITexture> texture_;
  VkBuffer staging_buffer_ = VK_NULL_HANDLE;
  VmaAllocation staging_allocation_ = VK_NULL_HANDLE;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
  RHITextureUploadStatus status_ = RHITextureUploadStatus::Failed;
};

} // namespace

std::unique_ptr<IRHITextureUpload>
BeginVulkanRHITextureUpload(IRHIDevice *device,
                            const RHITextureDataDesc &desc) {
  auto *vulkan_device = AsVulkan<VulkanRHIDevice>(device);
  if (!vulkan_device) {
    return nullptr;
  }
  return std::make_unique<VulkanTextureUpload>(vulkan_device, desc);
}

VulkanRHISampler::VulkanRHISampler(IRHIDevice *device,
                                   const RHISamplerDesc &desc) {
  auto *vulkan_device = static_cast<VulkanRHIDevice *>(device);
  logical_device_ = vulkan_device->NativeDevice();
  VkPhysicalDeviceFeatures supported_features{};
  VkPhysicalDeviceProperties properties{};
  vkGetPhysicalDeviceFeatures(vulkan_device->NativePhysicalDevice(),
                              &supported_features);
  vkGetPhysicalDeviceProperties(vulkan_device->NativePhysicalDevice(),
                                &properties);
  const bool anisotropy_enabled =
      supported_features.samplerAnisotropy == VK_TRUE &&
      desc.max_anisotropy > 1.0f;
  const float max_anisotropy =
      anisotropy_enabled
          ? std::clamp(desc.max_anisotropy, 1.0f,
                       properties.limits.maxSamplerAnisotropy)
          : 1.0f;

  VkSamplerCreateInfo sampler_info{};
  sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sampler_info.magFilter = ToVkFilter(desc.mag_filter);
  sampler_info.minFilter = ToVkFilter(desc.min_filter);
  sampler_info.addressModeU = ToVkAddressMode(desc.address_mode_u);
  sampler_info.addressModeV = ToVkAddressMode(desc.address_mode_v);
  sampler_info.addressModeW = ToVkAddressMode(desc.address_mode_w);
  sampler_info.anisotropyEnable = anisotropy_enabled ? VK_TRUE : VK_FALSE;
  sampler_info.maxAnisotropy = max_anisotropy;
  sampler_info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
  sampler_info.unnormalizedCoordinates = VK_FALSE;
  sampler_info.compareEnable = VK_FALSE;
  sampler_info.compareOp = VK_COMPARE_OP_ALWAYS;
  sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler_info.minLod = 0.0f;
  sampler_info.maxLod = desc.max_lod;
  sampler_info.mipLodBias = 0.0f;

  if (vkCreateSampler(logical_device_, &sampler_info, nullptr, &sampler_) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create sampler");
    sampler_ = VK_NULL_HANDLE;
  }
}

VulkanRHISampler::~VulkanRHISampler() {
  if (sampler_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
    vkDestroySampler(logical_device_, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
  }
}

VkImageView VulkanRHITexture::CreateFaceImageView(uint32_t face_index,
                                                  uint32_t mip_level) const {
  if (!is_cube_map_ || image_ == VK_NULL_HANDLE || face_index >= 6) {
    return VK_NULL_HANDLE;
  }

  VkFormat vk_format = ToVulkanFormat(format_);

  VkImageViewCreateInfo view_info{};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image_;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = vk_format;
  view_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
  view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  view_info.subresourceRange.baseMipLevel = mip_level;
  view_info.subresourceRange.levelCount = 1;
  view_info.subresourceRange.baseArrayLayer = face_index;
  view_info.subresourceRange.layerCount = 1;

  VkImageView face_view;
  if (vkCreateImageView(logical_device_, &view_info, nullptr, &face_view) !=
      VK_SUCCESS) {
    LOG_ERROR("Failed to create face image view for face={} mip={}", face_index,
              mip_level);
    return VK_NULL_HANDLE;
  }

  return face_view;
}

VkImageView VulkanRHITexture::NativeLayerView(uint32_t layer) const {
  if (layer_count_ == 1) {
    return layer == 0 ? image_view_ : VK_NULL_HANDLE;
  }
  return layer < layer_views_.size() ? layer_views_[layer] : VK_NULL_HANDLE;
}

} // namespace leisure
