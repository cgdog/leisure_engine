#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_object.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_queue.h"
#include "leisure/rhi/rhi_sync.h"

namespace leisure {
    /** Returns the default graphics backend for the target platform. */
    constexpr RHIBackend GetPlatformDefaultRHIBackend() {
#if defined(__EMSCRIPTEN__)
        return RHIBackend::WebGPU;
#elif defined(_WIN32)
        return RHIBackend::D3D12;
#elif defined(__APPLE__)
        return RHIBackend::Metal;
#else
        return RHIBackend::Vulkan;
#endif
    }

    /** Portable adapter-selection intent. Backends may use their closest
     * native match; Software is intended for validation and CI. */
    enum class RHIAdapterPreference {
        /** Explicitly use the platform's own adapter selection policy. */
        Default,
        /** Prefer a compatible discrete GPU, with other hardware as fallback. */
        HighPerformance,
        MinimumPower,
        Software,
    };

    /** Shared startup policy for both engine and standalone RHI clients. */
    inline constexpr RHIAdapterPreference kDefaultRHIAdapterPreference =
        RHIAdapterPreference::HighPerformance;

    enum class RHITextureFormatFeature : uint32_t {
        Sampled = 1u << 0u,
        ColorAttachment = 1u << 1u,
        DepthAttachment = 1u << 2u,
        Storage = 1u << 3u,
        TransferSrc = 1u << 4u,
        TransferDst = 1u << 5u,
        LinearFiltering = 1u << 6u,
        BlitSrc = 1u << 7u,
        BlitDst = 1u << 8u,
    };

    using RHITextureFormatFeatureFlags = uint32_t;

    constexpr RHITextureFormatFeatureFlags TextureFormatFeature(
        RHITextureFormatFeature feature) {
        return static_cast<RHITextureFormatFeatureFlags>(feature);
    }

    constexpr bool HasTextureFormatFeatures(
        RHITextureFormatFeatureFlags features,
        RHITextureFormatFeatureFlags required) {
        return (features & required) == required;
    }

    inline const char* RHITextureFormatFeatureName(
        RHITextureFormatFeature feature) {
        switch (feature) {
            case RHITextureFormatFeature::Sampled:
                return "Sampled";
            case RHITextureFormatFeature::ColorAttachment:
                return "ColorAttachment";
            case RHITextureFormatFeature::DepthAttachment:
                return "DepthAttachment";
            case RHITextureFormatFeature::Storage:
                return "Storage";
            case RHITextureFormatFeature::TransferSrc:
                return "TransferSrc";
            case RHITextureFormatFeature::TransferDst:
                return "TransferDst";
            case RHITextureFormatFeature::LinearFiltering:
                return "LinearFiltering";
            case RHITextureFormatFeature::BlitSrc:
                return "BlitSrc";
            case RHITextureFormatFeature::BlitDst:
                return "BlitDst";
            default:
                return "Unknown";
        }
    }

    inline std::string RHITextureFormatFeatureFlagsToString(
        RHITextureFormatFeatureFlags features) {
        if (features == 0u) {
            return "None";
        }

        std::string result;
        auto append_feature = [&](RHITextureFormatFeature feature) {
            const RHITextureFormatFeatureFlags flag =
                TextureFormatFeature(feature);
            if ((features & flag) == 0u) {
                return;
            }
            if (!result.empty()) {
                result += "|";
            }
            result += RHITextureFormatFeatureName(feature);
        };

        append_feature(RHITextureFormatFeature::Sampled);
        append_feature(RHITextureFormatFeature::ColorAttachment);
        append_feature(RHITextureFormatFeature::DepthAttachment);
        append_feature(RHITextureFormatFeature::Storage);
        append_feature(RHITextureFormatFeature::TransferSrc);
        append_feature(RHITextureFormatFeature::TransferDst);
        append_feature(RHITextureFormatFeature::LinearFiltering);
        append_feature(RHITextureFormatFeature::BlitSrc);
        append_feature(RHITextureFormatFeature::BlitDst);

        const RHITextureFormatFeatureFlags known =
            TextureFormatFeature(RHITextureFormatFeature::Sampled) |
            TextureFormatFeature(RHITextureFormatFeature::ColorAttachment) |
            TextureFormatFeature(RHITextureFormatFeature::DepthAttachment) |
            TextureFormatFeature(RHITextureFormatFeature::Storage) |
            TextureFormatFeature(RHITextureFormatFeature::TransferSrc) |
            TextureFormatFeature(RHITextureFormatFeature::TransferDst) |
            TextureFormatFeature(RHITextureFormatFeature::LinearFiltering) |
            TextureFormatFeature(RHITextureFormatFeature::BlitSrc) |
            TextureFormatFeature(RHITextureFormatFeature::BlitDst);
        const RHITextureFormatFeatureFlags unknown = features & ~known;
        if (unknown != 0u) {
            if (!result.empty()) {
                result += "|";
            }
            result += "Unknown(" + std::to_string(unknown) + ")";
        }
        return result.empty() ? "None" : result;
    }

    class IRHICommandBuffer;
    class IRenderer;

    class IRHITimestampQueryPool : public IRHIObject {
    public:
        virtual ~IRHITimestampQueryPool() = default;

        virtual uint32_t GetQueryCount() const = 0;
        virtual double GetTimestampPeriodNanoseconds() const = 0;
        virtual bool GetResults(std::vector<uint64_t>* out_ticks,
                                uint32_t first_query = 0,
                                uint32_t query_count = 0) = 0;

    protected:
        IRHITimestampQueryPool() = default;
    };

    /**
     * @brief Backend capability snapshot used by tests, tooling, and
     * cross-backend feature gates.
     */
    struct RHIBackendCapabilities {
        bool supports_compute = false;
        bool supports_wireframe = false;
        bool supports_buffer_readback = false;
        bool supports_texture_readback = false;
        bool supports_depth_sampling = false;
        bool supports_mrt = false;
        bool supports_timestamp_queries = false;
        /** Supports graphics secondary command buffers inside render passes. */
        bool supports_secondary_command_buffers = false;
        bool supports_descriptor_indexing = false;
        bool supports_bindless_resources = false;
        bool supports_swapchain_capture = false;
        bool supports_compressed_texture_family_bc = false;
        bool supports_compressed_texture_family_etc2 = false;
        bool supports_compressed_texture_family_astc = false;
        uint32_t max_color_attachments = 1;
        uint32_t max_texture_dimension_2d = 0;
        uint64_t max_storage_buffer_range = 0;
        /** Required byte alignment for storage-buffer descriptor offsets. */
        uint64_t min_storage_buffer_offset_alignment = 1;
    };

    /** Backend-neutral GPU allocator and residency budget snapshot. */
    struct RHIMemorySnapshot {
        bool available = false;
        /** Allocator block/allocation counters below are supported. */
        bool allocator_details_available = false;
        /** Current device/driver-reported memory usage. */
        uint64_t usage_bytes = 0;
        /** Current process budget or recommended working-set size. */
        uint64_t budget_bytes = 0;
        /** Bytes reserved in backend allocator blocks when available. */
        uint64_t allocator_block_bytes = 0;
        /** Bytes assigned to live backend allocations when available. */
        uint64_t allocator_allocation_bytes = 0;
        uint64_t allocation_count = 0;
        uint64_t block_count = 0;
    };

    /**
     * @brief RHI Device configuration structure.
     */
    struct RHIDeviceConfig {
        RHIBackend backend = GetPlatformDefaultRHIBackend();
        std::string application_name = "Leisure Engine";
        uint32_t application_version = 1;
        RHIAdapterPreference adapter_preference = kDefaultRHIAdapterPreference;
        /** Zero-based index in the backend's preference-ordered compatible
         * adapter list. Omit to select the first (best) adapter. */
        std::optional<uint32_t> adapter_index;
        bool enable_debug_validation = true;
        // Request platform surface and swapchain support. Disable for
        // headless/offscreen tests and tools.
        bool enable_presentation = true;

        /** Request optional native GPU/host clock correlation for diagnostics. */
        bool enable_queue_clock_calibration = false;
    };

    /**
     * @brief Abstract interface for RHI device management.
     *
     * Provides a backend-independent abstraction for:
     * - Graphics API instance creation (Vulkan/Metal/D3D12)
     * - Physical/adapter device selection
     * - Logical device creation
     * - Queue/command queue management
     *
     * Backend-specific implementations should inherit from this interface.
     */
    class IRHIDevice : public IRHIObject {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIDevice() = default;

        /**
         * @brief Initializes the graphics API instance and device.
         *
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize() = 0;

        RHIBackend GetBackend() const noexcept override = 0;

        /**
         * @brief Waits for all GPU operations to complete.
         */
        virtual void WaitIdle() = 0;

        /**
         * @brief Gets the name of the selected physical/adapter device.
         *
         * @return std::string device name.
         */
        virtual std::string GetDeviceName() const = 0;

        /** Returns a non-owning queue with the requested capabilities. */
        virtual IRHICommandQueue* GetQueue(RHIQueueType type) const = 0;

        /** Creates a monotonic timeline fence with an initial completed value. */
        virtual std::unique_ptr<IRHITimelineFence>
        CreateTimelineFence(uint64_t initial_value = 0) = 0;

        /**
         * @brief Returns whether the backend can sample from this texture format.
         */
        virtual bool SupportsTextureFormat(RHIFormat format) const = 0;

        /**
         * @brief Returns backend-supported features for a texture format.
         */
        virtual RHITextureFormatFeatureFlags GetTextureFormatFeatures(
            RHIFormat format) const = 0;

        /**
         * @brief Returns a conservative snapshot of backend feature support.
         */
        virtual RHIBackendCapabilities GetCapabilities() const = 0;

        /** Returns current GPU memory use/budget without synchronizing the GPU. */
        virtual RHIMemorySnapshot GetMemorySnapshot() const { return {}; }

        /**
         * @brief Creates a new command buffer.
         *
         * @return std::unique_ptr<IRHICommandBuffer> New command buffer instance.
         */
        virtual std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
            const RHICommandBufferDesc& desc = {}) = 0;

        /**
         * @brief Creates a timestamp query pool when supported.
         *
         * Returns nullptr when timestamp queries are unsupported or unavailable.
         */
        virtual std::unique_ptr<IRHITimestampQueryPool>
        CreateTimestampQueryPool(uint32_t query_count) {
            (void)query_count;
            return nullptr;
        }

    protected:
        IRHIDevice() = default;
    };

    /**
     * @brief Factory function to create a backend-specific RHI device instance.
     *
     * @param config Device configuration parameters.
     * @return std::unique_ptr<IRHIDevice> Backend-specific device implementation.
     */
    std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config);

    inline RHIFormat ChooseSupportedTextureFormat(
        const IRHIDevice& device,
        const std::vector<RHIFormat>& candidates,
        RHITextureFormatFeatureFlags required_features,
        RHIFormat fallback) {
        for (RHIFormat format : candidates) {
            if (HasTextureFormatFeatures(
                    device.GetTextureFormatFeatures(format),
                    required_features)) {
                return format;
            }
        }
        return fallback;
    }
}
