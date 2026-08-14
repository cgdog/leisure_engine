#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "leisure/rhi/rhi_object.h"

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
        Indirect = 0x00000010,
        CopySource = 0x00000020,
        CopyDestination = 0x00000040,
    };

    inline RHIBufferUsage operator|(RHIBufferUsage a, RHIBufferUsage b) {
        return static_cast<RHIBufferUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline RHIBufferUsage operator&(RHIBufferUsage a, RHIBufferUsage b) {
        return static_cast<RHIBufferUsage>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
    }

    /** Declares the intended physical memory domain for an RHI buffer. */
    enum class RHIMemoryClass : uint8_t {
        /** Device-local memory accessed through explicit upload/readback copies. */
        GpuOnly,
        /** Persistently CPU-writable memory for frequently updated GPU inputs. */
        CpuToGpu,
        /** CPU-readable memory used as a copy destination for readback. */
        GpuToCpu,
    };

    /** Complete backend-independent buffer creation description. */
    struct RHIBufferDesc {
        size_t size = 0;
        RHIBufferUsage usage = RHIBufferUsage::Storage;
        /** Element stride for structured storage views; zero for non-storage. */
        uint32_t structure_stride = 0;
        RHIMemoryClass memory_class = RHIMemoryClass::GpuOnly;
        const void* initial_data = nullptr;
        /** Bytes available at initial_data; zero means size when data is set. */
        size_t initial_data_size = 0;
        std::string debug_name;
    };

    /**
     * @brief Abstract interface for RHI buffer.
     * 
     * Provides a backend-independent abstraction for GPU buffers
     * (vertex buffers, index buffers, uniform buffers, etc.).
     */
    class IRHIBuffer : public IRHIObject {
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
     * @param desc Complete buffer size, usage, memory, and initial-data intent.
     * @return std::unique_ptr<IRHIBuffer> Backend-specific buffer implementation.
     */
    std::unique_ptr<IRHIBuffer> CreateRHIBuffer(
        IRHIDevice* device,
        const RHIBufferDesc& desc);
}
