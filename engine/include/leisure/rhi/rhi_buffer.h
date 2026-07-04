#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Buffer usage flags.
     */
    enum class RHIBufferUsage : uint32_t {
        Vertex = 0x00000001,
        Index = 0x00000002,
        Uniform = 0x00000004,
        Storage = 0x00000008,
    };

    inline RHIBufferUsage operator|(RHIBufferUsage a, RHIBufferUsage b) {
        return static_cast<RHIBufferUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline RHIBufferUsage operator&(RHIBufferUsage a, RHIBufferUsage b) {
        return static_cast<RHIBufferUsage>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
    }

    /**
     * @brief Abstract interface for RHI buffer.
     * 
     * Provides a backend-independent abstraction for GPU buffers
     * (vertex buffers, index buffers, uniform buffers, etc.).
     */
    class IRHIBuffer {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIBuffer() = default;

        /**
         * @brief Gets the buffer size in bytes.
         * 
         * @return size_t Buffer size.
         */
        virtual size_t GetSize() const = 0;

        /**
         * @brief Updates buffer contents.
         */
        virtual bool UpdateData(const void* data, size_t size, size_t offset = 0) = 0;

        /**
         * @brief Reads buffer contents into CPU memory.
         *
         * The caller is responsible for synchronizing GPU writes before
         * reading. This method only copies bytes from the backend-visible
         * buffer storage.
         */
        virtual bool ReadData(void* out_data, size_t size,
                              size_t offset = 0) const = 0;

        /**
         * @brief Returns whether the backend buffer was created successfully.
         */
        virtual bool IsValid() const = 0;

    protected:
        IRHIBuffer() = default;
    };

    /**
     * @brief Factory function to create a backend-specific buffer.
     * 
     * @param device RHI device for resource creation.
     * @param size Buffer size in bytes.
     * @param usage Buffer usage flags.
     * @param data Initial data (can be nullptr for uninitialized buffer).
     * @return std::unique_ptr<IRHIBuffer> Backend-specific buffer implementation.
     */
    std::unique_ptr<IRHIBuffer> CreateRHIBuffer(
        IRHIDevice* device,
        size_t size,
        RHIBufferUsage usage,
        const void* data = nullptr);
}
