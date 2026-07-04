#pragma once

#include <cstdint>
#include <cstddef>
#include <memory>
#include <vector>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Backend-independent texture format enumeration.
     */
    enum class RHITextureFormat : uint32_t {
        R8G8B8A8_UNORM = 1,
        R8G8B8A8_SRGB = 2,
        B8G8R8A8_UNORM = 3,
        B8G8R8A8_SRGB = 4,
        R8_UNORM = 5,
        R16G16B16A16_SFLOAT = 6,
        R16G16_SFLOAT = 7,
        R32G32B32A32_SFLOAT = 8,
        BC1_RGB_UNORM_BLOCK = 9,
        BC1_RGB_SRGB_BLOCK = 10,
        BC1_RGBA_UNORM_BLOCK = 11,
        BC1_RGBA_SRGB_BLOCK = 12,
        BC2_UNORM_BLOCK = 13,
        BC2_SRGB_BLOCK = 14,
        BC3_UNORM_BLOCK = 15,
        BC3_SRGB_BLOCK = 16,
        BC4_UNORM_BLOCK = 17,
        BC5_UNORM_BLOCK = 18,
        BC6H_UFLOAT_BLOCK = 19,
        BC6H_SFLOAT_BLOCK = 20,
        BC7_UNORM_BLOCK = 21,
        BC7_SRGB_BLOCK = 22,
        ETC2_R8G8B8_UNORM_BLOCK = 23,
        ETC2_R8G8B8_SRGB_BLOCK = 24,
        ETC2_R8G8B8A8_UNORM_BLOCK = 25,
        ETC2_R8G8B8A8_SRGB_BLOCK = 26,
        ASTC_4x4_UNORM_BLOCK = 27,
        ASTC_4x4_SRGB_BLOCK = 28,
        D32_SFLOAT = 29,
    };

    inline const char* RHITextureFormatName(RHITextureFormat format) {
        switch (format) {
            case RHITextureFormat::R8G8B8A8_UNORM:
                return "R8G8B8A8_UNORM";
            case RHITextureFormat::R8G8B8A8_SRGB:
                return "R8G8B8A8_SRGB";
            case RHITextureFormat::B8G8R8A8_UNORM:
                return "B8G8R8A8_UNORM";
            case RHITextureFormat::B8G8R8A8_SRGB:
                return "B8G8R8A8_SRGB";
            case RHITextureFormat::R8_UNORM:
                return "R8_UNORM";
            case RHITextureFormat::R16G16B16A16_SFLOAT:
                return "R16G16B16A16_SFLOAT";
            case RHITextureFormat::R16G16_SFLOAT:
                return "R16G16_SFLOAT";
            case RHITextureFormat::R32G32B32A32_SFLOAT:
                return "R32G32B32A32_SFLOAT";
            case RHITextureFormat::BC1_RGB_UNORM_BLOCK:
                return "BC1_RGB_UNORM_BLOCK";
            case RHITextureFormat::BC1_RGB_SRGB_BLOCK:
                return "BC1_RGB_SRGB_BLOCK";
            case RHITextureFormat::BC1_RGBA_UNORM_BLOCK:
                return "BC1_RGBA_UNORM_BLOCK";
            case RHITextureFormat::BC1_RGBA_SRGB_BLOCK:
                return "BC1_RGBA_SRGB_BLOCK";
            case RHITextureFormat::BC2_UNORM_BLOCK:
                return "BC2_UNORM_BLOCK";
            case RHITextureFormat::BC2_SRGB_BLOCK:
                return "BC2_SRGB_BLOCK";
            case RHITextureFormat::BC3_UNORM_BLOCK:
                return "BC3_UNORM_BLOCK";
            case RHITextureFormat::BC3_SRGB_BLOCK:
                return "BC3_SRGB_BLOCK";
            case RHITextureFormat::BC4_UNORM_BLOCK:
                return "BC4_UNORM_BLOCK";
            case RHITextureFormat::BC5_UNORM_BLOCK:
                return "BC5_UNORM_BLOCK";
            case RHITextureFormat::BC6H_UFLOAT_BLOCK:
                return "BC6H_UFLOAT_BLOCK";
            case RHITextureFormat::BC6H_SFLOAT_BLOCK:
                return "BC6H_SFLOAT_BLOCK";
            case RHITextureFormat::BC7_UNORM_BLOCK:
                return "BC7_UNORM_BLOCK";
            case RHITextureFormat::BC7_SRGB_BLOCK:
                return "BC7_SRGB_BLOCK";
            case RHITextureFormat::ETC2_R8G8B8_UNORM_BLOCK:
                return "ETC2_R8G8B8_UNORM_BLOCK";
            case RHITextureFormat::ETC2_R8G8B8_SRGB_BLOCK:
                return "ETC2_R8G8B8_SRGB_BLOCK";
            case RHITextureFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
                return "ETC2_R8G8B8A8_UNORM_BLOCK";
            case RHITextureFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
                return "ETC2_R8G8B8A8_SRGB_BLOCK";
            case RHITextureFormat::ASTC_4x4_UNORM_BLOCK:
                return "ASTC_4x4_UNORM_BLOCK";
            case RHITextureFormat::ASTC_4x4_SRGB_BLOCK:
                return "ASTC_4x4_SRGB_BLOCK";
            case RHITextureFormat::D32_SFLOAT:
                return "D32_SFLOAT";
            default:
                return "Unknown";
        }
    }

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
        Present,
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
         * @brief Returns whether the backend texture was created successfully.
         */
        virtual bool IsValid() const = 0;
        virtual uint32_t GetLayerCount() const = 0;
        virtual RHITextureState GetState(uint32_t layer = 0) const = 0;
        virtual void SetState(RHITextureState state, uint32_t layer = 0) = 0;

        /**
         * @brief Reads texture contents into CPU memory.
         *
         * The texture must be created with RHITextureUsage::TransferSrc.
         * The output buffer receives tightly packed rows when row_bytes is 0;
         * otherwise row_bytes must be at least the source row size. The caller
         * is responsible for synchronizing GPU writes before reading.
         */
        virtual bool ReadData(void* out_data, size_t data_size,
                              size_t row_bytes = 0,
                              uint32_t layer = 0,
                              uint32_t mip_level = 0) const = 0;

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
