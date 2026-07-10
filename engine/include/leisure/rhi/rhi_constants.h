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
     * @brief Cross-platform pipeline and vertex format constants.
     *
     * These values are owned by the engine. Backends must translate them to
     * their native attachment and vertex-attribute formats explicitly.
     */
    enum class RHIFormat : uint32_t {
        Undefined = 0,
        R32G32B32A32_SFLOAT = 1,
        R32G32B32A32_UINT = 2,
        R32G32B32_SFLOAT = 3,
        R32G32_SFLOAT = 4,
        R32_SFLOAT = 5,
        B8G8R8A8_SRGB = 6,
        B8G8R8A8_UNORM = 7,
        R8G8B8A8_UNORM = 8,
        R8G8B8A8_SRGB = 9,
        R16G16B16A16_SFLOAT = 10,
        D32_SFLOAT = 11,
    };

    /** Compatibility names for engine-owned RHIFormat values. */
    namespace Format {
        constexpr RHIFormat Undefined = RHIFormat::Undefined;
        constexpr RHIFormat R32G32B32A32_SFLOAT =
            RHIFormat::R32G32B32A32_SFLOAT;
        constexpr RHIFormat R32G32B32A32_UINT =
            RHIFormat::R32G32B32A32_UINT;
        constexpr RHIFormat R32G32B32_SFLOAT =
            RHIFormat::R32G32B32_SFLOAT;
        constexpr RHIFormat R32G32_SFLOAT = RHIFormat::R32G32_SFLOAT;
        constexpr RHIFormat R32_SFLOAT = RHIFormat::R32_SFLOAT;
        constexpr RHIFormat B8G8R8A8_SRGB = RHIFormat::B8G8R8A8_SRGB;
        constexpr RHIFormat B8G8R8A8_UNORM = RHIFormat::B8G8R8A8_UNORM;
        constexpr RHIFormat R8G8B8A8_UNORM = RHIFormat::R8G8B8A8_UNORM;
        constexpr RHIFormat R8G8B8A8_SRGB = RHIFormat::R8G8B8A8_SRGB;
        constexpr RHIFormat R16G16B16A16_SFLOAT =
            RHIFormat::R16G16B16A16_SFLOAT;
        constexpr RHIFormat D32_SFLOAT = RHIFormat::D32_SFLOAT;
    }
}
