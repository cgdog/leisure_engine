#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "leisure/rhi/rhi_object.h"

namespace leisure {
    class IRHIDevice;
    class IRHITexture;
    class IRHISampler;
    class IRHIBuffer;
    class IRHIPipeline;

    /**
     * @brief Descriptor type enumeration (backend-agnostic).
     */
    enum class RHIDescriptorType : uint32_t {
        CombinedImageSampler = 0,
        UniformBuffer = 1,
        ReadOnlyStorageBuffer = 2,
        ReadWriteStorageBuffer = 3,
    };

    /** View dimension required by the shader for a sampled texture. */
    enum class RHISampledTextureDimension : uint8_t {
        Texture2D,
        Texture2DArray,
        TextureCube,
    };

    /** Binding layout shared by shader reflection and pipeline creation. */
    struct RHIBindGroupLayoutBinding {
        uint32_t set = 0;
        uint32_t binding = 0;
        // Separate texture/sampler namespaces (D3D12 t#/s#) may assign the
        // sampler a different native register. UINT32_MAX means `binding`.
        uint32_t sampler_binding = UINT32_MAX;
        RHIDescriptorType descriptor_type = RHIDescriptorType::CombinedImageSampler;
        uint32_t descriptor_count = 1;
        uint32_t stage_flags = 0;  // Shader stage visibility flags
        RHISampledTextureDimension texture_dimension =
            RHISampledTextureDimension::Texture2D;
        /** Requires a non-filtering sampler, e.g. for scalar depth reads. */
        bool unfilterable_float = false;
    };

    /**
     * @brief Abstract interface for a typed bind-group layout.
     */
    class IRHIBindGroupLayout : public IRHIObject {
    public:
        virtual ~IRHIBindGroupLayout() = default;
        virtual bool IsValid() const = 0;
        virtual const std::vector<RHIBindGroupLayoutBinding>& GetBindings() const = 0;

    protected:
        IRHIBindGroupLayout() = default;
    };

    /**
     * @brief Typed descriptor binding object.
     *
     * Bind groups are the backend-neutral public handle for the resources that
     * get bound to a pipeline set. The initial implementation wraps existing
     * backend descriptor-set allocations; future backends can replace this with
     * native argument buffers, descriptor tables, or root descriptor records.
     */
    class IRHIBindGroup : public IRHIObject {
    public:
        virtual ~IRHIBindGroup() = default;

        /**
         * @brief Returns whether the backend bind group was allocated successfully.
         */
        virtual bool IsValid() const = 0;

    protected:
        IRHIBindGroup() = default;
    };

    /**
     * @brief Abstract interface for a typed bind-group pool.
     */
    class IRHIBindGroupPool : public IRHIObject {
    public:
        virtual ~IRHIBindGroupPool() = default;

        /**
         * @brief Allocates a typed bind group from the pool.
         */
        virtual std::unique_ptr<IRHIBindGroup> AllocateBindGroup(
            IRHIBindGroupLayout* layout) = 0;

        /**
         * @brief Allocates a typed bind group from a pipeline-owned layout.
         *
         * This is the preferred allocation path for renderer and conformance
         * code while pipeline layout ownership is being migrated toward typed
         * bind-group layout objects.
         */
        virtual std::unique_ptr<IRHIBindGroup> AllocateBindGroup(
            IRHIPipeline* pipeline, uint32_t set_index) = 0;

        /**
         * @brief Writes a combined image sampler descriptor into a bind group.
         */
        virtual void WriteImageSampler(IRHIBindGroup* bind_group,
                                       uint32_t binding,
                                       IRHITexture* texture,
                                       IRHISampler* sampler) = 0;

        /**
         * @brief Writes a buffer descriptor into a bind group.
         */
        virtual void WriteBuffer(IRHIBindGroup* bind_group, uint32_t binding,
                                 IRHIBuffer* buffer, size_t offset,
                                 size_t range,
                                 RHIDescriptorType descriptor_type) = 0;

        /**
         * @brief Resets the bind-group pool.
         */
        virtual void Reset() = 0;

        /**
         * @brief Frees a bind group's native allocation back to the pool.
         */
        virtual void FreeBindGroup(IRHIBindGroup* bind_group) = 0;

    protected:
        IRHIBindGroupPool() = default;
    };

    /**
     * @brief Factory to create a typed bind-group layout.
     */
    std::unique_ptr<IRHIBindGroupLayout> CreateRHIBindGroupLayout(
        IRHIDevice* device,
        const std::vector<RHIBindGroupLayoutBinding>& bindings);

    /**
     * @brief Factory to create a typed bind-group pool.
     */
    std::unique_ptr<IRHIBindGroupPool> CreateRHIBindGroupPool(
        IRHIDevice* device,
        uint32_t max_sets,
        const std::vector<RHIDescriptorType>& pool_types);
}
