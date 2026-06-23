#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace leisure {
    class IRHIDevice;
    class IRHITexture;
    class IRHISampler;
    class IRHIBuffer;

    /**
     * @brief Descriptor type enumeration (backend-agnostic).
     */
    enum class RHIDescriptorType : uint32_t {
        CombinedImageSampler = 0,
        UniformBuffer = 1,
        StorageBuffer = 2,
    };

    /**
     * @brief Descriptor set layout binding description.
     */
    struct RHIDescriptorSetLayoutBinding {
        uint32_t set = 0;
        uint32_t binding = 0;
        RHIDescriptorType descriptor_type = RHIDescriptorType::CombinedImageSampler;
        uint32_t descriptor_count = 1;
        uint32_t stage_flags = 0;  // Shader stage visibility flags
    };

    /**
     * @brief Abstract interface for a descriptor set layout.
     */
    class IRHIDescriptorSetLayout {
    public:
        virtual ~IRHIDescriptorSetLayout() = default;
        virtual void* GetNativeHandle() const = 0;

    protected:
        IRHIDescriptorSetLayout() = default;
    };

    /**
     * @brief Abstract interface for a descriptor pool.
     */
    class IRHIDescriptorPool {
    public:
        virtual ~IRHIDescriptorPool() = default;

        /**
         * @brief Allocates descriptor sets from the pool.
         *
         * @param layout Descriptor set layout to allocate against.
         * @param count Number of sets to allocate.
         * @return std::vector<void*> Native descriptor set handles.
         */
        virtual void* AllocateDescriptorSet(IRHIDescriptorSetLayout* layout) = 0;

        /**
         * @brief Allocates a descriptor set using a raw native layout handle.
         * Useful when the layout comes from a pipeline rather than a standalone
         * IRHIDescriptorSetLayout object.
         */
        virtual void* AllocateDescriptorSetWithRawLayout(void* raw_layout) = 0;

        /**
         * @brief Writes a combined image sampler descriptor.
         *
         * @param descriptor_set Native descriptor set handle.
         * @param binding Binding index.
         * @param texture Texture to bind.
         * @param sampler Sampler to bind.
         */
        virtual void WriteImageSampler(void* descriptor_set, uint32_t binding,
                                       IRHITexture* texture, IRHISampler* sampler) = 0;

        /**
         * @brief Writes a buffer descriptor.
         */
        virtual void WriteBuffer(void* descriptor_set, uint32_t binding,
                                 IRHIBuffer* buffer, size_t offset, size_t range,
                                 RHIDescriptorType descriptor_type) = 0;

        /**
         * @brief Resets the descriptor pool, freeing all allocated descriptor sets.
         * Must be called between frames if descriptor sets are allocated per-frame.
         */
        virtual void Reset() = 0;

        /**
         * @brief Frees a single descriptor set back to the pool.
         * Requires the pool to have been created with FREE_DESCRIPTOR_SET_BIT.
         */
        virtual void FreeDescriptorSet(void* descriptor_set) = 0;

    protected:
        IRHIDescriptorPool() = default;
    };

    /**
     * @brief Factory to create a descriptor set layout.
     */
    std::unique_ptr<IRHIDescriptorSetLayout> CreateRHIDescriptorSetLayout(
        IRHIDevice* device,
        const std::vector<RHIDescriptorSetLayoutBinding>& bindings);

    /**
     * @brief Factory to create a descriptor pool.
     */
    std::unique_ptr<IRHIDescriptorPool> CreateRHIDescriptorPool(
        IRHIDevice* device,
        uint32_t max_sets,
        const std::vector<RHIDescriptorType>& pool_types);
}
