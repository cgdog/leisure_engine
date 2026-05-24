#pragma once

#include <memory>

namespace leisure {
    /**
     * @brief Abstract interface for RHI semaphore.
     * 
     * Provides a backend-independent abstraction for GPU synchronization primitives.
     * Semaphores are used to synchronize operations within or across queues.
     */
    class IRHISemaphore {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHISemaphore() = default;

        /**
         * @brief Gets the native handle (backend-specific).
         * 
         * @return void* Native handle (VkSemaphore for Vulkan, etc.).
         */
        virtual void* GetNativeHandle() const = 0;

    protected:
        IRHISemaphore() = default;
    };

    /**
     * @brief Abstract interface for RHI fence.
     * 
     * Provides a backend-independent abstraction for CPU-GPU synchronization.
     * Fences allow the CPU to wait for GPU operations to complete.
     */
    class IRHIFence {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIFence() = default;

        /**
         * @brief Waits for the fence to be signaled.
         * 
         * @param timeout Timeout in nanoseconds. Use UINT64_MAX for infinite wait.
         * @return true if fence was signaled, false if timeout occurred.
         */
        virtual bool Wait(uint64_t timeout = UINT64_MAX) = 0;

        /**
         * @brief Resets the fence to unsignaled state.
         */
        virtual void Reset() = 0;

        /**
         * @brief Gets the native handle (backend-specific).
         * 
         * @return void* Native handle (VkFence for Vulkan, etc.).
         */
        virtual void* GetNativeHandle() const = 0;

    protected:
        IRHIFence() = default;
    };

    /**
     * @brief Factory function to create a backend-specific semaphore.
     * 
     * @param device RHI device for resource creation.
     * @return std::unique_ptr<IRHISemaphore> Backend-specific semaphore implementation.
     */
    std::unique_ptr<IRHISemaphore> CreateRHISemaphore(class IRHIDevice* device);

    /**
     * @brief Factory function to create a backend-specific fence.
     * 
     * @param device RHI device for resource creation.
     * @param signaled Initial state of the fence.
     * @return std::unique_ptr<IRHIFence> Backend-specific fence implementation.
     */
    std::unique_ptr<IRHIFence> CreateRHIFence(class IRHIDevice* device, bool signaled = false);
}
