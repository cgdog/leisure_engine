#pragma once

#include <cstdint>

namespace leisure {
    /**
     * @brief Cross-platform primitive topology constants.
     */
    namespace Topology {
        constexpr uint32_t TriangleList = 0;
        constexpr uint32_t LineList = 1;
        constexpr uint32_t PointList = 2;
    }

    /**
     * @brief Cross-platform polygon mode constants.
     */
    namespace PolygonMode {
        constexpr uint32_t Fill = 0;
        constexpr uint32_t Line = 1;
        constexpr uint32_t Point = 2;
    }

    /**
     * @brief Cross-platform cull mode constants.
     */
    namespace CullMode {
        constexpr uint32_t None = 0;
        constexpr uint32_t Front = 1;
        constexpr uint32_t Back = 2;
    }

    /**
     * @brief Cross-platform front face constants.
     */
    namespace FrontFace {
        constexpr uint32_t Clockwise = 0;
        constexpr uint32_t CounterClockwise = 1;
    }

    /**
     * @brief Cross-platform vertex input rate constants.
     */
    namespace InputRate {
        constexpr uint32_t Vertex = 0;
        constexpr uint32_t Instance = 1;
    }

    /**
     * @brief Cross-platform color component flags.
     */
    namespace ColorComponent {
        constexpr uint32_t R = 0x1;
        constexpr uint32_t G = 0x2;
        constexpr uint32_t B = 0x4;
        constexpr uint32_t A = 0x8;
        constexpr uint32_t RGBA = 0xF;
    }

    /**
     * @brief Cross-platform dynamic state flags.
     */
    namespace DynamicState {
        constexpr uint32_t Viewport = 0x1;
        constexpr uint32_t Scissor = 0x2;
    }

    /** Cross-platform shader-stage visibility flags. */
    namespace ShaderStage {
        constexpr uint32_t Vertex = 0x1;
        constexpr uint32_t Fragment = 0x2;
        constexpr uint32_t Compute = 0x4;
    }

    /**
     * @brief Backend-independent resource and vertex data format.
     *
     * A format has one stable engine-owned identity whether it is used by a
     * texture, render attachment, or vertex attribute. Backends must translate
     * every supported use to native resource and view formats explicitly.
     */
    enum class RHIFormat : uint32_t {
        Undefined = 0,
        R8_UNORM,
        R8G8B8A8_UNORM,
        R8G8B8A8_SRGB,
        B8G8R8A8_UNORM,
        B8G8R8A8_SRGB,
        R16G16_SFLOAT,
        R16G16B16A16_SFLOAT,
        R32_SFLOAT,
        R32G32_SFLOAT,
        R32G32B32_SFLOAT,
        R32G32B32A32_SFLOAT,
        R32G32B32A32_UINT,
        D32_SFLOAT,
        BC1_RGB_UNORM_BLOCK,
        BC1_RGB_SRGB_BLOCK,
        BC1_RGBA_UNORM_BLOCK,
        BC1_RGBA_SRGB_BLOCK,
        BC2_UNORM_BLOCK,
        BC2_SRGB_BLOCK,
        BC3_UNORM_BLOCK,
        BC3_SRGB_BLOCK,
        BC4_UNORM_BLOCK,
        BC5_UNORM_BLOCK,
        BC6H_UFLOAT_BLOCK,
        BC6H_SFLOAT_BLOCK,
        BC7_UNORM_BLOCK,
        BC7_SRGB_BLOCK,
        ETC2_R8G8B8_UNORM_BLOCK,
        ETC2_R8G8B8_SRGB_BLOCK,
        ETC2_R8G8B8A8_UNORM_BLOCK,
        ETC2_R8G8B8A8_SRGB_BLOCK,
        ASTC_4x4_UNORM_BLOCK,
        ASTC_4x4_SRGB_BLOCK,
    };

    /** Returns a stable diagnostic name for an engine format. */
    inline const char* RHIFormatName(RHIFormat format) {
        switch (format) {
            case RHIFormat::Undefined: return "Undefined";
            case RHIFormat::R8_UNORM: return "R8_UNORM";
            case RHIFormat::R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
            case RHIFormat::R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
            case RHIFormat::B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
            case RHIFormat::B8G8R8A8_SRGB: return "B8G8R8A8_SRGB";
            case RHIFormat::R16G16_SFLOAT: return "R16G16_SFLOAT";
            case RHIFormat::R16G16B16A16_SFLOAT:
                return "R16G16B16A16_SFLOAT";
            case RHIFormat::R32_SFLOAT: return "R32_SFLOAT";
            case RHIFormat::R32G32_SFLOAT: return "R32G32_SFLOAT";
            case RHIFormat::R32G32B32_SFLOAT: return "R32G32B32_SFLOAT";
            case RHIFormat::R32G32B32A32_SFLOAT:
                return "R32G32B32A32_SFLOAT";
            case RHIFormat::R32G32B32A32_UINT:
                return "R32G32B32A32_UINT";
            case RHIFormat::D32_SFLOAT: return "D32_SFLOAT";
            case RHIFormat::BC1_RGB_UNORM_BLOCK:
                return "BC1_RGB_UNORM_BLOCK";
            case RHIFormat::BC1_RGB_SRGB_BLOCK:
                return "BC1_RGB_SRGB_BLOCK";
            case RHIFormat::BC1_RGBA_UNORM_BLOCK:
                return "BC1_RGBA_UNORM_BLOCK";
            case RHIFormat::BC1_RGBA_SRGB_BLOCK:
                return "BC1_RGBA_SRGB_BLOCK";
            case RHIFormat::BC2_UNORM_BLOCK: return "BC2_UNORM_BLOCK";
            case RHIFormat::BC2_SRGB_BLOCK: return "BC2_SRGB_BLOCK";
            case RHIFormat::BC3_UNORM_BLOCK: return "BC3_UNORM_BLOCK";
            case RHIFormat::BC3_SRGB_BLOCK: return "BC3_SRGB_BLOCK";
            case RHIFormat::BC4_UNORM_BLOCK: return "BC4_UNORM_BLOCK";
            case RHIFormat::BC5_UNORM_BLOCK: return "BC5_UNORM_BLOCK";
            case RHIFormat::BC6H_UFLOAT_BLOCK:
                return "BC6H_UFLOAT_BLOCK";
            case RHIFormat::BC6H_SFLOAT_BLOCK:
                return "BC6H_SFLOAT_BLOCK";
            case RHIFormat::BC7_UNORM_BLOCK: return "BC7_UNORM_BLOCK";
            case RHIFormat::BC7_SRGB_BLOCK: return "BC7_SRGB_BLOCK";
            case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
                return "ETC2_R8G8B8_UNORM_BLOCK";
            case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
                return "ETC2_R8G8B8_SRGB_BLOCK";
            case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
                return "ETC2_R8G8B8A8_UNORM_BLOCK";
            case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
                return "ETC2_R8G8B8A8_SRGB_BLOCK";
            case RHIFormat::ASTC_4x4_UNORM_BLOCK:
                return "ASTC_4x4_UNORM_BLOCK";
            case RHIFormat::ASTC_4x4_SRGB_BLOCK:
                return "ASTC_4x4_SRGB_BLOCK";
            default: return "Unknown";
        }
    }
}
