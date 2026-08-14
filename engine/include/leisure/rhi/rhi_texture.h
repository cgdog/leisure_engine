#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_object.h"

namespace leisure {
class IRHIDevice;

/**
 * @brief Texture usage flags.
 */
enum class RHITextureUsage : uint32_t {
  Sampled = 0x00000001,
  ColorAttachment = 0x00000002,
  TransferSrc = 0x00000004,
  TransferDst = 0x00000008,
  Storage = 0x00000010,
  DepthAttachment = 0x00000020,
};

enum class RHITextureState : uint8_t {
  Undefined,
  ShaderRead,
  ShaderWrite,
  ColorAttachment,
  DepthRead,
  DepthWrite,
  CopySource,
  CopyDestination,
  Present,
};

inline RHITextureUsage operator|(RHITextureUsage a, RHITextureUsage b) {
  return static_cast<RHITextureUsage>(static_cast<uint32_t>(a) |
                                      static_cast<uint32_t>(b));
}

inline RHITextureUsage operator&(RHITextureUsage a, RHITextureUsage b) {
  return static_cast<RHITextureUsage>(static_cast<uint32_t>(a) &
                                      static_cast<uint32_t>(b));
}

/**
 * @brief Sampler filter mode.
 */
enum class RHISamplerFilter : uint32_t {
  Nearest = 0,
  Linear = 1,
};

/**
 * @brief Sampler address mode.
 */
enum class RHISamplerAddressMode : uint32_t {
  Repeat = 0,
  MirroredRepeat = 1,
  ClampToEdge = 2,
  ClampToBorder = 3,
};

/**
 * @brief Sampler creation descriptor.
 */
struct RHISamplerDesc {
  RHISamplerFilter min_filter = RHISamplerFilter::Linear;
  RHISamplerFilter mag_filter = RHISamplerFilter::Linear;
  RHISamplerAddressMode address_mode_u = RHISamplerAddressMode::Repeat;
  RHISamplerAddressMode address_mode_v = RHISamplerAddressMode::Repeat;
  RHISamplerAddressMode address_mode_w = RHISamplerAddressMode::Repeat;
  float max_anisotropy = 1.0f;
  float max_lod = 0.0f;
};

/**
 * @brief Abstract interface for RHI texture.
 *
 * Provides a backend-independent abstraction for GPU textures/images.
 */
class IRHITexture : public IRHIObject {
public:
  /**
   * @brief Virtual destructor.
   */
  virtual ~IRHITexture() = default;

  /**
   * @brief Gets the texture width.
   */
  virtual uint32_t GetWidth() const = 0;

  /**
   * @brief Gets the texture height.
   */
  virtual uint32_t GetHeight() const = 0;

  /**
   * @brief Gets the texture format.
   */
  virtual RHIFormat GetFormat() const = 0;

  /**
   * @brief Returns whether the backend texture was created successfully.
   */
  virtual bool IsValid() const = 0;
  virtual uint32_t GetLayerCount() const = 0;
  virtual uint32_t GetMipLevels() const = 0;
  virtual RHITextureState GetState(uint32_t layer = 0,
                                   uint32_t mip_level = 0) const = 0;
  virtual void SetState(RHITextureState state, uint32_t layer = 0,
                        uint32_t mip_level = 0) = 0;

  /**
   * @brief Reads texture contents into CPU memory.
   *
   * The texture must be created with RHITextureUsage::TransferSrc.
   * The output buffer receives tightly packed rows when row_bytes is 0;
   * otherwise row_bytes must be at least the source row size. The caller
   * is responsible for synchronizing GPU writes before reading.
   */
  virtual bool ReadData(void *out_data, size_t data_size, size_t row_bytes = 0,
                        uint32_t layer = 0, uint32_t mip_level = 0) const = 0;

protected:
  IRHITexture() = default;
};

/**
 * @brief Abstract interface for RHI sampler.
 */
class IRHISampler : public IRHIObject {
public:
  /**
   * @brief Virtual destructor.
   */
  virtual ~IRHISampler() = default;

  /**
   * @brief Returns whether the backend sampler was created successfully.
   */
  virtual bool IsValid() const = 0;

protected:
  IRHISampler() = default;
};

/**
 * @brief Factory function to create a backend-specific texture.
 *
 * @param device RHI device for resource creation.
 * @param width Texture width in pixels.
 * @param height Texture height in pixels.
 * @param format Texture format.
 * @param usage Texture usage flags.
 * @param data Pixel data (can be nullptr for empty texture).
 * @return std::unique_ptr<IRHITexture> Backend-specific texture implementation.
 */
std::unique_ptr<IRHITexture> CreateRHITexture(IRHIDevice *device,
                                              uint32_t width, uint32_t height,
                                              RHIFormat format,
                                              RHITextureUsage usage,
                                              const void *data = nullptr);

/**
 * @brief Data for one face of a cube map.
 */
struct CubeMapFaceData {
  const void *data = nullptr;
  uint32_t width = 0;
  uint32_t height = 0;
};

/**
 * @brief Pixel data for a single mip/layer subresource.
 */
struct RHITextureSubresourceData {
  const void *data = nullptr;
  size_t data_size = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth = 1;
  uint32_t mip_level = 0;
  uint32_t array_layer = 0;
};

/** Optional resource-creation hint for backends with optimized clear values.
 * It does not define render-pass load behavior; callers must still request a
 * clear explicitly when beginning an attachment. */
struct RHITextureOptimizedClearValue {
  std::array<float, 4> color = {0.0f, 0.0f, 0.0f, 0.0f};
  float depth = 1.0f;
  uint32_t stencil = 0;

  bool operator==(const RHITextureOptimizedClearValue &) const = default;
};

/**
 * @brief Backend-independent texture data description.
 *
 * This path is used for container formats such as KTX2 where data may
 * already be block-compressed and arranged across explicit mip levels.
 */
struct RHITextureDataDesc {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth = 1;
  uint32_t layers = 1;
  uint32_t mip_levels = 1;
  RHIFormat format = RHIFormat::R8G8B8A8_UNORM;
  RHITextureUsage usage = RHITextureUsage::Sampled;
  bool cube_compatible = false;
  std::optional<RHITextureOptimizedClearValue> optimized_clear_value;
  std::vector<RHITextureSubresourceData> subresources;
};

/**
 * @brief Non-blocking texture upload state.
 */
enum class RHITextureUploadStatus : uint8_t {
  InProgress,
  Complete,
  Failed,
};

/**
 * @brief Owns an in-flight texture upload and its backend staging resources.
 *
 * BeginRHITextureUpload copies every supplied subresource before returning, so
 * the caller may release or reuse the source bytes immediately. Poll never
 * waits for queue or device idle. TakeTexture succeeds exactly once after Poll
 * reports Complete.
 */
class IRHITextureUpload {
public:
  virtual ~IRHITextureUpload() = default;
  virtual RHITextureUploadStatus Poll() = 0;
  virtual std::unique_ptr<IRHITexture> TakeTexture() = 0;

protected:
  IRHITextureUpload() = default;
};

/**
 * @brief Factory function to create a cube map texture (6 faces, array layers).
 *
 * @param device RHI device for resource creation.
 * @param face_size Width/height of each cube face.
 * @param format Texture format.
 * @param usage Texture usage flags.
 * @param mip_levels Number of mip levels (0 = generate full chain).
 * @param faces Array of 6 face data pointers (can be nullptr for empty).
 * @return std::unique_ptr<IRHITexture> Backend-specific cube map texture.
 */
std::unique_ptr<IRHITexture>
CreateRHICubeMap(IRHIDevice *device, uint32_t face_size,
                 RHIFormat format, RHITextureUsage usage,
                 uint32_t mip_levels = 1,
                 const CubeMapFaceData *faces = nullptr);

/**
 * @brief Factory function to create a texture from explicit subresources.
 */
std::unique_ptr<IRHITexture> CreateRHITexture(IRHIDevice *device,
                                              const RHITextureDataDesc &desc);

/**
 * @brief Begins a backend-neutral texture upload.
 *
 * Backends with asynchronous upload support return an in-progress ticket.
 * Other backends may complete the existing synchronous creation path before
 * returning and expose it through an already-complete ticket.
 */
std::unique_ptr<IRHITextureUpload>
BeginRHITextureUpload(IRHIDevice *device, const RHITextureDataDesc &desc);

/**
 * @brief Creates a 2D texture array.
 */
std::unique_ptr<IRHITexture>
CreateRHITextureArray(IRHIDevice *device, uint32_t width, uint32_t height,
                      uint32_t layers, RHIFormat format,
                      RHITextureUsage usage);

/**
 * @brief Factory function to create a backend-specific sampler.
 *
 * @param device RHI device for resource creation.
 * @param desc Sampler creation descriptor.
 * @return std::unique_ptr<IRHISampler> Backend-specific sampler implementation.
 */
std::unique_ptr<IRHISampler> CreateRHISampler(IRHIDevice *device,
                                              const RHISamplerDesc &desc);
} // namespace leisure
