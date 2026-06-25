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

    namespace ShaderStage {
        constexpr uint32_t Vertex = 0x1;
        constexpr uint32_t Fragment = 0x2;
        constexpr uint32_t Compute = 0x4;
    }

    /**
     * @brief Cross-platform format constants (Vulkan formats as base).
     * 
     * Note: These are Vulkan VkFormat values. Other backends should map their
     * native formats to these constants or provide conversion functions.
     */
    namespace Format {
        constexpr uint32_t R32G32B32A32_SFLOAT = 106; // VK_FORMAT_R32G32B32A32_SFLOAT
        constexpr uint32_t R32G32B32A32_UINT = 107;
        constexpr uint32_t R32G32B32_SFLOAT = 100;   // VK_FORMAT_R32G32B32_SFLOAT
        constexpr uint32_t R32G32_SFLOAT = 97;        // VK_FORMAT_R32G32_SFLOAT
        constexpr uint32_t R32_SFLOAT = 96;           // VK_FORMAT_R32_SFLOAT
        constexpr uint32_t B8G8R8A8_SRGB = 44;        // VK_FORMAT_B8G8R8A8_SRGB
        constexpr uint32_t B8G8R8A8_UNORM = 43;       // VK_FORMAT_B8G8R8A8_UNORM
        constexpr uint32_t R8G8B8A8_UNORM = 37;       // VK_FORMAT_R8G8B8A8_UNORM
        constexpr uint32_t R8G8B8A8_SRGB = 1001;
        constexpr uint32_t R16G16B16A16_SFLOAT = 1002;
        constexpr uint32_t D32_SFLOAT = 126;           // VK_FORMAT_D32_SFLOAT
    }
}
