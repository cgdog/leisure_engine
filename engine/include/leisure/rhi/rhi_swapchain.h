#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {
    /**
     * @brief Backend-neutral presentation behavior requested by a product.
     *
     * Backends map these goals to their native present modes. A policy may
     * fall back to the next safest supported behavior, but native API enums
     * and platform-specific queue semantics are never exposed to applications.
     */
    enum class PresentationPolicy {
        /** Tear-free display synchronization with stable FIFO-like pacing. */
        Synchronized,
        /** Prefer the newest ready frame without tearing or running FIFO-deep. */
        LowLatencyNoTearing,
        /** Present without display synchronization; visible tearing is allowed. */
        UncappedAllowTearing,
    };

    /** Backend-owned synchronization attached to one acquired image. */
    class IRHIPresentToken : public IRHIObject {
    public:
        virtual ~IRHIPresentToken() = default;

    protected:
        IRHIPresentToken() = default;
    };

    /** Move-only result of acquiring one presentable swapchain image. */
    struct RHIAcquiredImage {
        uint32_t image_index = 0;
        std::unique_ptr<IRHIPresentToken> present_token;
        // Set by the frame scheduler when a compositor may publish the previous
        // completed image while the GPU renders this one.
        bool allow_deferred_composition = false;

        explicit operator bool() const { return present_token != nullptr; }
    };

    enum class RHINativeSurfaceType {
        Unknown,
        GLFW,
        MacOSMetalLayer,
        /** Host-owned UTF-8 selector for the canvas, valid for the surface lifetime. */
        WebCanvas,
    };

    struct RHINativeSurface {
        RHINativeSurfaceType type = RHINativeSurfaceType::Unknown;
        void* handle = nullptr;

        bool IsValid() const {
            return type != RHINativeSurfaceType::Unknown && handle != nullptr;
        }
    };

    /**
     * @brief Swapchain configuration structure.
     */
    struct SwapchainConfig {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t max_frames_in_flight = 3;
        /** Enables alpha-composited presentation for this committed swapchain.
         * Native framebuffer capability is owned by the window/surface and is
         * intentionally separate from this active presentation mode. */
        bool transparent = false;
        /**
         * Allows a presentation backend to discard pixels hidden by another
         * window. Disable this while an opaque cover protects a startup
         * handoff so the first uncovered image remains fully defined.
         */
        bool allow_present_clipping = true;
        /** Product-level presentation goal mapped by the active RHI backend. */
        PresentationPolicy presentation_policy =
            PresentationPolicy::Synchronized;
    };

    /**
     * @brief CPU-readable RGBA8 snapshot of a rendered swapchain image.
     *
     * This is intended for development tooling, screenshots, documentation
     * generation, and automated visual checks. It may stall the GPU.
     */
    struct RHISwapchainCapture {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> rgba8;
    };

    /**
     * @brief Abstract interface for swapchain management.
     * 
     * Provides a backend-independent abstraction for:
     * - Swapchain creation and recreation
     * - Image acquisition and presentation
     * - Window resize handling
     * - Surface format selection
     * 
     * Backend-specific implementations should inherit from this interface.
     * 
     * Note: This interface only manages swapchain images and synchronization primitives.
     * Command buffers, frame indexing, and rendering logic are managed by Engine/Renderer layers.
     */
    class IRHISwapchain : public IRHIObject {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHISwapchain() = default;

        /**
         * @brief Initializes the swapchain with the given native surface.
         * 
         * @param device RHI device instance.
         * @param surface Native surface descriptor.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize(IRHIDevice* device,
                                const RHINativeSurface& surface,
                                const SwapchainConfig& config) = 0;

        /**
         * @brief Recreates the swapchain (e.g., after window resize).
         * 
         * @param new_width New swapchain width.
         * @param new_height New swapchain height.
         * @return true if recreation succeeds, false otherwise.
         */
        virtual bool Recreate(uint32_t new_width, uint32_t new_height) = 0;

        /**
         * Reconfigures extent and active transparency as one transaction.
         * Implementations must not report success until every requested field
         * is committed. A rejected exact mode must leave the prior swapchain
         * usable whenever the native API can reject it before replacement.
         */
        virtual bool Reconfigure(const SwapchainConfig& config) = 0;

        /** Acquires an image and its opaque queue/present synchronization. */
        virtual bool AcquireNextImage(RHIAcquiredImage* out_image) = 0;

        /** Presents a previously acquired and submitted image. */
        virtual bool Present(RHIAcquiredImage&& image) = 0;

        /**
         * @brief Returns whether the backend swapchain was created successfully.
         */
        virtual bool IsValid() const = 0;

        /**
         * @brief Captures a rendered swapchain image into CPU-readable RGBA8.
         *
         * The image must have completed rendering and be in present layout.
         * Implementations may perform a synchronous GPU readback.
         */
        virtual bool CaptureImage(uint32_t image_index,
                                  RHISwapchainCapture* out_capture) = 0;

        /**
         * @brief Gets the number of images in the swapchain.
         * 
         * @return uint32_t Number of swapchain images.
         */
        virtual uint32_t GetImageCount() const = 0;

        /**
         * @brief Gets the current swapchain width.
         * 
         * @return uint32_t Current width in pixels.
         */
        virtual uint32_t GetWidth() const = 0;

        /**
         * @brief Gets the current swapchain height.
         * 
         * @return uint32_t Current height in pixels.
         */
        virtual uint32_t GetHeight() const = 0;

        virtual RHIFormat GetColorFormat() const = 0;

    protected:
        IRHISwapchain() = default;
    };

    /**
     * @brief Factory function to create a backend-specific swapchain instance.
     * 
     * @return std::unique_ptr<IRHISwapchain> Backend-specific swapchain implementation.
    */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain(RHIBackend backend);
}
