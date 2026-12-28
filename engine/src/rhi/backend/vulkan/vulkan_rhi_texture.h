#pragma once

#include "leisure/rhi/rhi_texture.h"
#include <vector>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

namespace leisure {
class IRHIDevice;

struct PackedSubresource {
  const RHITextureSubresourceData *source = nullptr;
  size_t offset = 0;
};

/**
 * @brief Vulkan-based texture implementation.
 */
class VulkanRHITexture
    : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHITexture,
                              IRHITexture> {
public:
  /**
   * @brief Constructs a Vulkan texture.
   */
  VulkanRHITexture(IRHIDevice *device, uint32_t width, uint32_t height,
                   RHIFormat format, RHITextureUsage usage,
                   const void *data);

  VulkanRHITexture(IRHIDevice *device, const RHITextureDataDesc &desc);
  VulkanRHITexture(IRHIDevice *device, const RHITextureDataDesc &desc,
                   bool upload_subresources);

  /**
   * @brief Constructs a Vulkan cube map texture.
   */
  VulkanRHITexture(IRHIDevice *device, uint32_t face_size,
                   RHIFormat format, RHITextureUsage usage,
                   uint32_t mip_levels, const CubeMapFaceData *faces);

  VulkanRHITexture(IRHIDevice *device, uint32_t width, uint32_t height,
                   uint32_t layers, RHIFormat format,
                   RHITextureUsage usage);

  /**
   * @brief Destroys the texture.
   */
  ~VulkanRHITexture() override;

  uint32_t GetWidth() const override { return width_; }
  uint32_t GetHeight() const override { return height_; }
  RHIFormat GetFormat() const override { return format_; }
  bool IsValid() const override {
    return image_ != VK_NULL_HANDLE && image_view_ != VK_NULL_HANDLE;
  }
  VkImage NativeImage() const { return image_; }
  bool SupportsReadback() const {
    return (usage_ & RHITextureUsage::TransferSrc) == RHITextureUsage::TransferSrc;
  }
  VkImageView NativeImageView() const { return image_view_; }
  VkImageView NativeLayerView(uint32_t layer) const;
  uint32_t GetLayerCount() const override { return layer_count_; }
  uint32_t GetMipLevels() const override { return mip_levels_; }
  RHITextureState GetState(uint32_t layer = 0,
                           uint32_t mip_level = 0) const override;
  void SetState(RHITextureState state, uint32_t layer = 0,
                uint32_t mip_level = 0) override;
  bool ReadData(void *out_data, size_t data_size, size_t row_bytes = 0,
                uint32_t layer = 0, uint32_t mip_level = 0) const override;

  /**
   * @brief Gets the number of mip levels.
   */
  bool IsCubeMap() const { return is_cube_map_; }

  /**
   * @brief Generate mipmaps for this texture using vkCmdBlitImage.
   */
  void GenerateMipmaps();

  /**
   * @brief Creates a 2D image view for a single face and mip level of a cube
   * map. Caller must destroy the returned VkImageView with vkDestroyImageView.
   * Returns VK_NULL_HANDLE if this is not a cube map.
   */
  VkImageView CreateFaceImageView(uint32_t face_index,
                                  uint32_t mip_level) const;

private:
  void CreateImage(VkFormat vk_format, VkImageUsageFlags vk_usage,
                   const void *data);
  void CreateImageView(VkFormat vk_format);
  void UploadData(const void *data);
  void UploadCubeFaces(const CubeMapFaceData *faces);
  bool CreateCubeStagingBuffer(const CubeMapFaceData *faces,
                               size_t face_size_bytes, size_t total_size,
                               VkBuffer *out_buffer,
                               VmaAllocation *out_allocation);
  void RecordCubeUploadCommands(VkCommandBuffer cmd_buffer,
                                VkBuffer staging_buffer,
                                size_t face_size_bytes) const;
  bool CreateTextureStagingBuffer(const void *data, size_t image_size,
                                  VkBuffer *out_buffer,
                                  VmaAllocation *out_allocation);
  void RecordTextureUploadCommands(VkCommandBuffer cmd_buffer,
                                   VkBuffer staging_buffer) const;
  void UploadSubresources(const RHITextureDataDesc &desc);
  bool CreateSubresourceStagingBuffer(size_t total_size, VkBuffer *out_buffer,
                                      VmaAllocation *out_allocation);
  void SubmitSubresourceUpload(VkBuffer staging_buffer,
                               VmaAllocation staging_allocation,
                               const std::vector<PackedSubresource> &packed);
  bool CopyTextureToStagingBuffer(VkBuffer staging_buffer, uint32_t mip_level,
                                  uint32_t layer, uint32_t mip_width,
                                  uint32_t mip_height, uint32_t row_bytes,
                                  size_t bytes_per_pixel,
                                  RHITextureState source_state) const;
  bool ReadStagingBuffer(void *out_data, size_t required_size,
                         VmaAllocation staging_allocation) const;
  void RecordMipmapBlits(VkCommandBuffer cmd_buffer);
  void RecordMipmapBlit(VkCommandBuffer cmd_buffer,
                        VkImageMemoryBarrier &barrier,
                        uint32_t mip_level, int32_t mip_width,
                        int32_t mip_height);
  void RecordFinalMipLayoutTransition(VkCommandBuffer cmd_buffer,
                                      VkImageMemoryBarrier &barrier);
  bool CreateCubeImage(uint32_t face_size);
  void CreateCubeImageView();
  bool CreateArrayImage();
  void CreateArrayImageViews();

  VkDevice logical_device_ = VK_NULL_HANDLE;
  VmaAllocator allocator_ = VK_NULL_HANDLE;
  VkImage image_ = VK_NULL_HANDLE;
  VmaAllocation allocation_ = VK_NULL_HANDLE;
  VkImageView image_view_ = VK_NULL_HANDLE;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  RHIFormat format_;
  RHITextureUsage usage_ = RHITextureUsage::Sampled;
  VkQueue graphics_queue_ = VK_NULL_HANDLE;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  uint32_t mip_levels_ = 1;
  uint32_t layer_count_ = 1;
  bool is_cube_map_ = false;
  std::vector<VkImageView> layer_views_;
  std::vector<RHITextureState> states_{RHITextureState::Undefined};
};

std::unique_ptr<IRHITextureUpload>
BeginVulkanRHITextureUpload(IRHIDevice *device,
                            const RHITextureDataDesc &desc);

/**
 * @brief Vulkan-based sampler implementation.
 */
class VulkanRHISampler
    : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHISampler,
                              IRHISampler> {
public:
  /**
   * @brief Constructs a Vulkan sampler.
   *
   * @param device RHI device for resource creation.
   * @param desc Sampler creation descriptor.
   */
  VulkanRHISampler(IRHIDevice *device, const RHISamplerDesc &desc);

  /**
   * @brief Destroys the sampler.
   */
  ~VulkanRHISampler() override;

  bool IsValid() const override { return sampler_ != VK_NULL_HANDLE; }
  VkSampler NativeSampler() const { return sampler_; }

private:
  VkDevice logical_device_ = VK_NULL_HANDLE;
  VkSampler sampler_ = VK_NULL_HANDLE;
};
} // namespace leisure
