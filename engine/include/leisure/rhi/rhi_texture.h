#pragma once

#include <cstdint>
#include <cstddef>
#include <memory>
#include <vector>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Texture format enumeration (maps to Vulkan VkFormat).
     */
    enum class RHITextureFormat : uint32_t {
        R8G8B8A8_UNORM = 37,    // VK_FORMAT_R8G8B8A8_UNORM
        R8G8B8A8_SRGB = 43,     // VK_FORMAT_R8G8B8A8_SRGB
        B8G8R8A8_UNORM = 44,    // VK_FORMAT_B8G8R8A8_UNORM
        B8G8R8A8_SRGB = 50,     // VK_FORMAT_B8G8R8A8_SRGB
        R8_UNORM = 9,           // VK_FORMAT_R8_UNORM
        R16G16B16A16_SFLOAT = 97,  // VK_FORMAT_R16G16B16A16_SFLOAT
        R16G16_SFLOAT = 83,        // VK_FORMAT_R16G16_SFLOAT
        R32G32B32A32_SFLOAT = 109, // VK_FORMAT_R32G32B32A32_SFLOAT
        BC1_RGB_UNORM_BLOCK = 131,     // VK_FORMAT_BC1_RGB_UNORM_BLOCK
        BC1_RGB_SRGB_BLOCK = 132,      // VK_FORMAT_BC1_RGB_SRGB_BLOCK
        BC1_RGBA_UNORM_BLOCK = 133,    // VK_FORMAT_BC1_RGBA_UNORM_BLOCK
        BC1_RGBA_SRGB_BLOCK = 134,     // VK_FORMAT_BC1_RGBA_SRGB_BLOCK
        BC2_UNORM_BLOCK = 135,         // VK_FORMAT_BC2_UNORM_BLOCK
        BC2_SRGB_BLOCK = 136,          // VK_FORMAT_BC2_SRGB_BLOCK
        BC3_UNORM_BLOCK = 137,         // VK_FORMAT_BC3_UNORM_BLOCK
        BC3_SRGB_BLOCK = 138,          // VK_FORMAT_BC3_SRGB_BLOCK
        BC4_UNORM_BLOCK = 139,         // VK_FORMAT_BC4_UNORM_BLOCK
        BC5_UNORM_BLOCK = 141,         // VK_FORMAT_BC5_UNORM_BLOCK
        BC6H_UFLOAT_BLOCK = 143,       // VK_FORMAT_BC6H_UFLOAT_BLOCK
        BC6H_SFLOAT_BLOCK = 144,       // VK_FORMAT_BC6H_SFLOAT_BLOCK
        BC7_UNORM_BLOCK = 145,         // VK_FORMAT_BC7_UNORM_BLOCK
        BC7_SRGB_BLOCK = 146,          // VK_FORMAT_BC7_SRGB_BLOCK
        ETC2_R8G8B8_UNORM_BLOCK = 147, // VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK
        ETC2_R8G8B8_SRGB_BLOCK = 148,  // VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK
        ETC2_R8G8B8A8_UNORM_BLOCK = 151, // VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK
        ETC2_R8G8B8A8_SRGB_BLOCK = 152,  // VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK
        ASTC_4x4_UNORM_BLOCK = 157,    // VK_FORMAT_ASTC_4x4_UNORM_BLOCK
        ASTC_4x4_SRGB_BLOCK = 158,     // VK_FORMAT_ASTC_4x4_SRGB_BLOCK
        D32_SFLOAT = 126,           // VK_FORMAT_D32_SFLOAT
    };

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
        ColorAttachment,
        DepthAttachment,
    };

    inline RHITextureUsage operator|(RHITextureUsage a, RHITextureUsage b) {
        return static_cast<RHITextureUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline RHITextureUsage operator&(RHITextureUsage a, RHITextureUsage b) {
        return static_cast<RHITextureUsage>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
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
    class IRHITexture {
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
        virtual RHITextureFormat GetFormat() const = 0;

        /**
         * @brief Gets the native image handle (VkImage for Vulkan).
         */
        virtual void* GetNativeImage() const = 0;

        /**
         * @brief Gets the native image view handle (VkImageView for Vulkan).
         */
        virtual void* GetNativeImageView() const = 0;

        virtual void* GetNativeLayerView(uint32_t layer) const = 0;
        virtual uint32_t GetLayerCount() const = 0;
        virtual RHITextureState GetState(uint32_t layer = 0) const = 0;
        virtual void SetState(RHITextureState state, uint32_t layer = 0) = 0;

    protected:
        IRHITexture() = default;
    };

    /**
     * @brief Abstract interface for RHI sampler.
     */
    class IRHISampler {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHISampler() = default;

        /**
         * @brief Gets the native sampler handle (VkSampler for Vulkan).
         */
        virtual void* GetNativeHandle() const = 0;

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
    std::unique_ptr<IRHITexture> CreateRHITexture(
        IRHIDevice* device,
        uint32_t width,
        uint32_t height,
        RHITextureFormat format,
        RHITextureUsage usage,
        const void* data = nullptr);

    /**
     * @brief Data for one face of a cube map.
     */
    struct CubeMapFaceData {
        const void* data = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    /**
     * @brief Pixel data for a single mip/layer subresource.
     */
    struct RHITextureSubresourceData {
        const void* data = nullptr;
        size_t data_size = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t depth = 1;
        uint32_t mip_level = 0;
        uint32_t array_layer = 0;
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
        RHITextureFormat format = RHITextureFormat::R8G8B8A8_UNORM;
        RHITextureUsage usage = RHITextureUsage::Sampled;
        bool cube_compatible = false;
        std::vector<RHITextureSubresourceData> subresources;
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
    std::unique_ptr<IRHITexture> CreateRHICubeMap(
        IRHIDevice* device,
        uint32_t face_size,
        RHITextureFormat format,
        RHITextureUsage usage,
        uint32_t mip_levels = 1,
        const CubeMapFaceData* faces = nullptr);

    /**
     * @brief Factory function to create a texture from explicit subresources.
     */
    std::unique_ptr<IRHITexture> CreateRHITexture(
        IRHIDevice* device,
        const RHITextureDataDesc& desc);

    /**
     * @brief Creates a 2D texture array.
     */
    std::unique_ptr<IRHITexture> CreateRHITextureArray(
        IRHIDevice* device,
        uint32_t width,
        uint32_t height,
        uint32_t layers,
        RHITextureFormat format,
        RHITextureUsage usage);

    /**
     * @brief Factory function to create a backend-specific sampler.
     *
     * @param device RHI device for resource creation.
     * @param desc Sampler creation descriptor.
     * @return std::unique_ptr<IRHISampler> Backend-specific sampler implementation.
     */
    std::unique_ptr<IRHISampler> CreateRHISampler(
        IRHIDevice* device,
        const RHISamplerDesc& desc);
}
