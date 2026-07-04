#include "rhi/backend/vulkan/vulkan_ibl_baker.h"

#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_factory.h"
#include "rhi/backend/vulkan/vulkan_rhi_device.h"
#include "rhi/backend/vulkan/vulkan_rhi_format.h"
#include "rhi/backend/vulkan/vulkan_rhi_texture.h"

#include <leisure/core/logger.h>
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace leisure {
namespace {

struct BakePushConstants {
    uint32_t face_index = 0;
    float roughness = 0.0f;
    float padding[2] = {0.0f, 0.0f};
};

struct VulkanPipelineResource {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
};

struct FullscreenVertex {
    float position[2];
    float texcoord[2];
};

VulkanRHITexture* AsVulkanTexture(IRHITexture* texture) {
    return dynamic_cast<VulkanRHITexture*>(texture);
}

VkImage NativeImage(IRHITexture* texture) {
    auto* vulkan_texture = AsVulkanTexture(texture);
    return vulkan_texture && vulkan_texture->IsValid() ?
        vulkan_texture->NativeImage() : VK_NULL_HANDLE;
}

VkImageView NativeImageView(IRHITexture* texture) {
    auto* vulkan_texture = AsVulkanTexture(texture);
    return vulkan_texture && vulkan_texture->IsValid() ?
        vulkan_texture->NativeImageView() : VK_NULL_HANDLE;
}

std::vector<char> ReadBinaryFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        LOG_ERROR("Failed to open shader: {}", path.string());
        return {};
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    std::vector<char> data(static_cast<size_t>(size));
    if (!file.read(data.data(), size)) {
        LOG_ERROR("Failed to read shader: {}", path.string());
        return {};
    }
    return data;
}

std::filesystem::path FindShaderPath(const std::string& hdr_path, const char* shader_file) {
    std::vector<std::filesystem::path> candidates;
    candidates.push_back(std::filesystem::current_path() / "shaders" / shader_file);
    candidates.push_back(std::filesystem::current_path() / "engine" / "shaders" / shader_file);

    std::filesystem::path env_path(hdr_path);
    if (env_path.has_parent_path()) {
        std::filesystem::path runtime_or_repo_root =
            env_path.parent_path().parent_path().parent_path();
        candidates.push_back(runtime_or_repo_root / "shaders" / shader_file);
        candidates.push_back(runtime_or_repo_root / "engine" / "shaders" / shader_file);
    }

    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(candidate)) {
            return candidate;
        }
    }

    return candidates.front();
}

VkShaderModule CreateShaderModule(VkDevice device, const std::filesystem::path& path) {
    std::vector<char> bytecode = ReadBinaryFile(path);
    if (bytecode.empty()) {
        return VK_NULL_HANDLE;
    }

    VkShaderModuleCreateInfo create_info{};
    create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    create_info.codeSize = bytecode.size();
    create_info.pCode = reinterpret_cast<const uint32_t*>(bytecode.data());

    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &create_info, nullptr, &module) != VK_SUCCESS) {
        LOG_ERROR("Failed to create shader module: {}", path.string());
    }
    return module;
}

VulkanPipelineResource CreateFullscreenPipeline(VkDevice device,
                                                const std::filesystem::path& vertex_shader_path,
                                                const std::filesystem::path& fragment_shader_path,
                                                VkFormat color_format,
                                                VkDescriptorSetLayout descriptor_set_layout,
                                                uint32_t push_constant_size) {
    VulkanPipelineResource resource;

    VkShaderModule vertex_module = CreateShaderModule(device, vertex_shader_path);
    VkShaderModule fragment_module = CreateShaderModule(device, fragment_shader_path);
    if (vertex_module == VK_NULL_HANDLE || fragment_module == VK_NULL_HANDLE) {
        if (vertex_module != VK_NULL_HANDLE) vkDestroyShaderModule(device, vertex_module, nullptr);
        if (fragment_module != VK_NULL_HANDLE) vkDestroyShaderModule(device, fragment_module, nullptr);
        return resource;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_module;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_module;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding_desc{};
    binding_desc.binding = 0;
    binding_desc.stride = sizeof(FullscreenVertex);
    binding_desc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[2]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[0].offset = offsetof(FullscreenVertex, position);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[1].offset = offsetof(FullscreenVertex, texcoord);

    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding_desc;
    vertex_input.vertexAttributeDescriptionCount = 2;
    vertex_input.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo input_assembly{};
    input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport_state{};
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = 1;
    viewport_state.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState color_blend_attachment{};
    color_blend_attachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo color_blending{};
    color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    color_blending.attachmentCount = 1;
    color_blending.pAttachments = &color_blend_attachment;

    VkPipelineDepthStencilStateCreateInfo depth_stencil{};
    depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth_stencil.depthTestEnable = VK_FALSE;
    depth_stencil.depthWriteEnable = VK_FALSE;

    VkDynamicState dynamic_states[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamic_state{};
    dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.dynamicStateCount = 2;
    dynamic_state.pDynamicStates = dynamic_states;

    VkPushConstantRange push_range{};
    if (push_constant_size > 0) {
        push_range.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        push_range.offset = 0;
        push_range.size = push_constant_size;
    }

    VkDescriptorSetLayout set_layouts[] = {descriptor_set_layout};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    if (descriptor_set_layout != VK_NULL_HANDLE) {
        layout_info.setLayoutCount = 1;
        layout_info.pSetLayouts = set_layouts;
    }
    if (push_constant_size > 0) {
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &push_range;
    }

    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &resource.layout) != VK_SUCCESS) {
        LOG_ERROR("Failed to create IBL bake pipeline layout");
        vkDestroyShaderModule(device, vertex_module, nullptr);
        vkDestroyShaderModule(device, fragment_module, nullptr);
        return resource;
    }

    VkPipelineRenderingCreateInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachmentFormats = &color_format;

    VkGraphicsPipelineCreateInfo pipeline_info{};
    pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline_info.pNext = &rendering_info;
    pipeline_info.stageCount = 2;
    pipeline_info.pStages = stages;
    pipeline_info.pVertexInputState = &vertex_input;
    pipeline_info.pInputAssemblyState = &input_assembly;
    pipeline_info.pViewportState = &viewport_state;
    pipeline_info.pRasterizationState = &rasterizer;
    pipeline_info.pMultisampleState = &multisampling;
    pipeline_info.pDepthStencilState = &depth_stencil;
    pipeline_info.pColorBlendState = &color_blending;
    pipeline_info.pDynamicState = &dynamic_state;
    pipeline_info.layout = resource.layout;
    pipeline_info.renderPass = VK_NULL_HANDLE;

    if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr,
                                  &resource.pipeline) != VK_SUCCESS) {
        LOG_ERROR("Failed to create IBL bake pipeline");
        vkDestroyPipelineLayout(device, resource.layout, nullptr);
        resource.layout = VK_NULL_HANDLE;
    }

    vkDestroyShaderModule(device, vertex_module, nullptr);
    vkDestroyShaderModule(device, fragment_module, nullptr);
    return resource;
}

void DestroyPipelineResource(VkDevice device, VulkanPipelineResource* resource) {
    if (resource->pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, resource->pipeline, nullptr);
        resource->pipeline = VK_NULL_HANDLE;
    }
    if (resource->layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, resource->layout, nullptr);
        resource->layout = VK_NULL_HANDLE;
    }
}

void TransitionImage(VkCommandBuffer cmd,
                     VkImage image,
                     VkImageLayout old_layout,
                     VkImageLayout new_layout,
                     VkAccessFlags src_access,
                     VkAccessFlags dst_access,
                     VkPipelineStageFlags src_stage,
                     VkPipelineStageFlags dst_stage,
                     uint32_t base_mip,
                     uint32_t level_count,
                     uint32_t base_layer,
                     uint32_t layer_count) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = old_layout;
    barrier.newLayout = new_layout;
    barrier.srcAccessMask = src_access;
    barrier.dstAccessMask = dst_access;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = base_mip;
    barrier.subresourceRange.levelCount = level_count;
    barrier.subresourceRange.baseArrayLayer = base_layer;
    barrier.subresourceRange.layerCount = layer_count;

    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0,
                         0, nullptr, 0, nullptr, 1, &barrier);
}

VkDescriptorSetLayout CreateSourceDescriptorSetLayout(VkDevice device) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = 1;
    info.pBindings = &binding;

    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    if (vkCreateDescriptorSetLayout(device, &info, nullptr, &layout) != VK_SUCCESS) {
        LOG_ERROR("Failed to create IBL source descriptor set layout");
    }
    return layout;
}

VkDescriptorPool CreateDescriptorPool(VkDevice device, uint32_t max_sets) {
    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = max_sets;

    VkDescriptorPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = max_sets;
    info.poolSizeCount = 1;
    info.pPoolSizes = &pool_size;

    VkDescriptorPool pool = VK_NULL_HANDLE;
    if (vkCreateDescriptorPool(device, &info, nullptr, &pool) != VK_SUCCESS) {
        LOG_ERROR("Failed to create IBL descriptor pool");
    }
    return pool;
}

VkDescriptorSet AllocateAndWriteSourceSet(VkDevice device,
                                          VkDescriptorPool pool,
                                          VkDescriptorSetLayout layout,
                                          IRHITexture* texture,
                                          IRHISampler* sampler) {
    auto* vulkan_sampler = dynamic_cast<VulkanRHISampler*>(sampler);
    if (!vulkan_sampler || !vulkan_sampler->IsValid()) {
        LOG_ERROR("IBL descriptor write received an invalid or non-Vulkan sampler");
        return VK_NULL_HANDLE;
    }

    VkDescriptorSetAllocateInfo alloc_info{};
    alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc_info.descriptorPool = pool;
    alloc_info.descriptorSetCount = 1;
    alloc_info.pSetLayouts = &layout;

    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(device, &alloc_info, &set) != VK_SUCCESS) {
        LOG_ERROR("Failed to allocate IBL descriptor set");
        return VK_NULL_HANDLE;
    }

    VkDescriptorImageInfo image_info{};
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_info.imageView = NativeImageView(texture);
    if (image_info.imageView == VK_NULL_HANDLE) {
        LOG_ERROR("IBL descriptor write received an invalid or non-Vulkan texture");
        return VK_NULL_HANDLE;
    }
    image_info.sampler = vulkan_sampler->NativeSampler();

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &image_info;

    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    return set;
}

bool CreateFullscreenVertexBuffer(VmaAllocator allocator,
                                  VkBuffer* out_buffer,
                                  VmaAllocation* out_allocation) {
    const FullscreenVertex vertices[3] = {
        {{-1.0f, -1.0f}, {0.0f, 0.0f}},
        {{ 3.0f, -1.0f}, {2.0f, 0.0f}},
        {{-1.0f,  3.0f}, {0.0f, 2.0f}},
    };

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizeof(vertices);
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo alloc_info{};
    alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

    if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
                        out_buffer, out_allocation, nullptr) != VK_SUCCESS) {
        LOG_ERROR("Failed to create IBL fullscreen vertex buffer");
        return false;
    }

    void* mapped = nullptr;
    if (vmaMapMemory(allocator, *out_allocation, &mapped) != VK_SUCCESS) {
        LOG_ERROR("Failed to map IBL fullscreen vertex buffer");
        vmaDestroyBuffer(allocator, *out_buffer, *out_allocation);
        *out_buffer = VK_NULL_HANDLE;
        *out_allocation = VK_NULL_HANDLE;
        return false;
    }
    std::memcpy(mapped, vertices, sizeof(vertices));
    vmaUnmapMemory(allocator, *out_allocation);
    return true;
}

void RenderFullscreen(VkCommandBuffer cmd,
                      const VulkanPipelineResource& pipeline,
                      VkDescriptorSet descriptor_set,
                      VkBuffer vertex_buffer,
                      VkImageView target_view,
                      VkFormat target_format,
                      uint32_t width,
                      uint32_t height,
                      const BakePushConstants* push_constants) {
    VkRenderingAttachmentInfo color_attachment{};
    color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color_attachment.imageView = target_view;
    color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color_attachment.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};

    VkRenderingInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering_info.renderArea.offset = {0, 0};
    rendering_info.renderArea.extent = {width, height};
    rendering_info.layerCount = 1;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachments = &color_attachment;

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = {width, height};

    (void)target_format;
    vkCmdBeginRendering(cmd, &rendering_info);
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.pipeline);
    VkDeviceSize vertex_offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer, &vertex_offset);
    if (descriptor_set != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout,
                                0, 1, &descriptor_set, 0, nullptr);
    }
    if (push_constants) {
        vkCmdPushConstants(cmd, pipeline.layout, VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(BakePushConstants), push_constants);
    }
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
}

bool RenderCubeMapPass(VkCommandBuffer cmd,
                       VulkanRHITexture* target,
                       RHITextureFormat target_format,
                       uint32_t base_size,
                       uint32_t mip_levels,
                       const VulkanPipelineResource& pipeline,
                       VkDescriptorSet descriptor_set,
                       VkBuffer vertex_buffer,
                       std::vector<VkImageView>* views_to_destroy) {
    if (!target || !target->IsValid()) {
        return false;
    }

    VkImage image = target->NativeImage();
    TransitionImage(cmd, image,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    0,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    0, mip_levels, 0, 6);

    VkFormat vk_format = ToVulkanFormat(target_format);
    for (uint32_t mip = 0; mip < mip_levels; ++mip) {
        uint32_t size = std::max(1u, base_size >> mip);
        float roughness = mip_levels > 1 ?
            static_cast<float>(mip) / static_cast<float>(mip_levels - 1) : 0.0f;

        for (uint32_t face = 0; face < 6; ++face) {
            VkImageView view = target->CreateFaceImageView(face, mip);
            if (view == VK_NULL_HANDLE) {
                return false;
            }
            views_to_destroy->push_back(view);

            BakePushConstants push{};
            push.face_index = face;
            push.roughness = roughness;

            RenderFullscreen(cmd, pipeline, descriptor_set, vertex_buffer,
                             view, vk_format, size, size, &push);
        }
    }

    TransitionImage(cmd, image,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    0, mip_levels, 0, 6);
    for (uint32_t layer = 0; layer < target->GetLayerCount(); ++layer) {
        target->SetState(RHITextureState::ShaderRead, layer);
    }
    return true;
}

bool RenderTexture2DPass(VkCommandBuffer cmd,
                         IRHITexture* target,
                         RHITextureFormat target_format,
                         uint32_t width,
                         uint32_t height,
                         const VulkanPipelineResource& pipeline,
                         VkBuffer vertex_buffer) {
    VkImage image = NativeImage(target);
    VkImageView image_view = NativeImageView(target);
    if (image == VK_NULL_HANDLE || image_view == VK_NULL_HANDLE) {
        return false;
    }

    TransitionImage(cmd, image,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    0,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    0, 1, 0, 1);

    RenderFullscreen(cmd, pipeline, VK_NULL_HANDLE, vertex_buffer,
                     image_view,
                     ToVulkanFormat(target_format), width, height, nullptr);

    TransitionImage(cmd, image,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    0, 1, 0, 1);
    target->SetState(RHITextureState::ShaderRead);
    return true;
}

} // namespace

bool BakeEnvironmentIBLWithVulkan(IRHIDevice* device,
                                  const std::string& hdr_path,
                                  const float* hdr_data,
                                  int hdr_width,
                                  int hdr_height,
                                  uint32_t env_cube_size,
                                  VulkanIBLBakeResult* out_result) {
    if (!device || !hdr_data || hdr_width <= 0 || hdr_height <= 0 || !out_result) {
        return false;
    }

    VkDevice logical_device = static_cast<VulkanRHIDevice*>(device)->NativeDevice();
    VmaAllocator allocator = static_cast<VulkanRHIDevice*>(device)->NativeVmaAllocator();
    VkQueue queue = static_cast<VulkanRHIDevice*>(device)->NativeGraphicsQueue();
    VkCommandPool command_pool = static_cast<VulkanRHIDevice*>(device)->NativeCommandPool();
    if (logical_device == VK_NULL_HANDLE || allocator == VK_NULL_HANDLE ||
        queue == VK_NULL_HANDLE || command_pool == VK_NULL_HANDLE) {
        LOG_ERROR("Invalid Vulkan device handles for IBL baking");
        return false;
    }

    const RHITextureFormat env_format = RHITextureFormat::R16G16B16A16_SFLOAT;
    const RHITextureFormat lut_format = RHITextureFormat::R16G16_SFLOAT;
    const uint32_t irradiance_size = 32;
    const uint32_t prefiltered_size = 128;
    const uint32_t prefiltered_mip_levels = 5;
    const uint32_t brdf_lut_size = 256;

    LOG_INFO("Baking IBL textures on GPU: env={}x{}, irradiance={}x{}, prefilter={}x{} ({} mips), BRDF LUT={}x{}",
                env_cube_size, env_cube_size,
                irradiance_size, irradiance_size,
                prefiltered_size, prefiltered_size, prefiltered_mip_levels,
                brdf_lut_size, brdf_lut_size);

    auto equirect_texture = CreateRHITexture(
        device,
        static_cast<uint32_t>(hdr_width),
        static_cast<uint32_t>(hdr_height),
        RHITextureFormat::R32G32B32A32_SFLOAT,
        RHITextureUsage::Sampled,
        hdr_data);

    RHISamplerDesc clamp_sampler_desc;
    clamp_sampler_desc.min_filter = RHISamplerFilter::Linear;
    clamp_sampler_desc.mag_filter = RHISamplerFilter::Linear;
    clamp_sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
    clamp_sampler_desc.max_lod = 0.0f;
    auto equirect_sampler = CreateRHISampler(device, clamp_sampler_desc);

    auto env_cube = CreateRHICubeMap(device, env_cube_size, env_format,
                                     RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
                                     1, nullptr);
    auto env_sampler = CreateRHISampler(device, clamp_sampler_desc);

    auto irradiance_texture = CreateRHICubeMap(device, irradiance_size, env_format,
                                               RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
                                               1, nullptr);

    RHISamplerDesc prefilter_sampler_desc = clamp_sampler_desc;
    prefilter_sampler_desc.max_lod = static_cast<float>(prefiltered_mip_levels - 1);
    auto prefiltered_texture = CreateRHICubeMap(device, prefiltered_size, env_format,
                                                RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
                                                prefiltered_mip_levels, nullptr);

    auto brdf_lut_texture = CreateRHITexture(device, brdf_lut_size, brdf_lut_size,
                                             lut_format,
                                             RHITextureUsage::ColorAttachment | RHITextureUsage::Sampled,
                                             nullptr);

    if (!equirect_texture || !equirect_sampler || !env_cube || !env_sampler ||
        !irradiance_texture || !prefiltered_texture || !brdf_lut_texture) {
        LOG_ERROR("Failed to create IBL bake textures");
        return false;
    }

    VkDescriptorSetLayout source_layout = CreateSourceDescriptorSetLayout(logical_device);
    VkDescriptorPool descriptor_pool = CreateDescriptorPool(logical_device, 2);
    if (source_layout == VK_NULL_HANDLE || descriptor_pool == VK_NULL_HANDLE) {
        if (source_layout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);
        if (descriptor_pool != VK_NULL_HANDLE) vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
        return false;
    }

    VkDescriptorSet equirect_set = AllocateAndWriteSourceSet(
        logical_device, descriptor_pool, source_layout,
        equirect_texture.get(), equirect_sampler.get());
    VkDescriptorSet env_cube_set = AllocateAndWriteSourceSet(
        logical_device, descriptor_pool, source_layout,
        env_cube.get(), env_sampler.get());
    if (equirect_set == VK_NULL_HANDLE || env_cube_set == VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
        vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);
        return false;
    }

    std::filesystem::path equirect_vert = FindShaderPath(hdr_path, "equirect_to_cube.vert.spv");
    std::filesystem::path equirect_frag = FindShaderPath(hdr_path, "equirect_to_cube.frag.spv");
    std::filesystem::path irradiance_vert = FindShaderPath(hdr_path, "irradiance_convolution.vert.spv");
    std::filesystem::path irradiance_frag = FindShaderPath(hdr_path, "irradiance_convolution.frag.spv");
    std::filesystem::path prefilter_vert = FindShaderPath(hdr_path, "prefilter.vert.spv");
    std::filesystem::path prefilter_frag = FindShaderPath(hdr_path, "prefilter.frag.spv");
    std::filesystem::path brdf_vert = FindShaderPath(hdr_path, "brdf_lut.vert.spv");
    std::filesystem::path brdf_frag = FindShaderPath(hdr_path, "brdf_lut.frag.spv");

    VulkanPipelineResource equirect_pipeline = CreateFullscreenPipeline(
        logical_device, equirect_vert, equirect_frag, ToVulkanFormat(env_format),
        source_layout, sizeof(BakePushConstants));
    VulkanPipelineResource irradiance_pipeline = CreateFullscreenPipeline(
        logical_device, irradiance_vert, irradiance_frag, ToVulkanFormat(env_format),
        source_layout, sizeof(BakePushConstants));
    VulkanPipelineResource prefilter_pipeline = CreateFullscreenPipeline(
        logical_device, prefilter_vert, prefilter_frag, ToVulkanFormat(env_format),
        source_layout, sizeof(BakePushConstants));
    VulkanPipelineResource brdf_pipeline = CreateFullscreenPipeline(
        logical_device, brdf_vert, brdf_frag, ToVulkanFormat(lut_format),
        VK_NULL_HANDLE, 0);

    if (equirect_pipeline.pipeline == VK_NULL_HANDLE ||
        irradiance_pipeline.pipeline == VK_NULL_HANDLE ||
        prefilter_pipeline.pipeline == VK_NULL_HANDLE ||
        brdf_pipeline.pipeline == VK_NULL_HANDLE) {
        DestroyPipelineResource(logical_device, &equirect_pipeline);
        DestroyPipelineResource(logical_device, &irradiance_pipeline);
        DestroyPipelineResource(logical_device, &prefilter_pipeline);
        DestroyPipelineResource(logical_device, &brdf_pipeline);
        vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
        vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);
        return false;
    }

    VkBuffer fullscreen_vertex_buffer = VK_NULL_HANDLE;
    VmaAllocation fullscreen_vertex_allocation = VK_NULL_HANDLE;
    if (!CreateFullscreenVertexBuffer(allocator, &fullscreen_vertex_buffer,
                                      &fullscreen_vertex_allocation)) {
        DestroyPipelineResource(logical_device, &equirect_pipeline);
        DestroyPipelineResource(logical_device, &irradiance_pipeline);
        DestroyPipelineResource(logical_device, &prefilter_pipeline);
        DestroyPipelineResource(logical_device, &brdf_pipeline);
        vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
        vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);
        return false;
    }

    VkCommandBufferAllocateInfo alloc_info{};
    alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc_info.commandPool = command_pool;
    alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc_info.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(logical_device, &alloc_info, &cmd) != VK_SUCCESS) {
        LOG_ERROR("Failed to allocate IBL bake command buffer");
        vmaDestroyBuffer(allocator, fullscreen_vertex_buffer, fullscreen_vertex_allocation);
        DestroyPipelineResource(logical_device, &equirect_pipeline);
        DestroyPipelineResource(logical_device, &irradiance_pipeline);
        DestroyPipelineResource(logical_device, &prefilter_pipeline);
        DestroyPipelineResource(logical_device, &brdf_pipeline);
        vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
        vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);
        return false;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin_info);

    std::vector<VkImageView> views_to_destroy;
    views_to_destroy.reserve(6 + 6 + 6 * prefiltered_mip_levels);

    bool ok = true;
    ok = ok && RenderCubeMapPass(cmd,
                                 dynamic_cast<VulkanRHITexture*>(env_cube.get()),
                                 env_format, env_cube_size, 1,
                                 equirect_pipeline, equirect_set,
                                 fullscreen_vertex_buffer, &views_to_destroy);
    ok = ok && RenderCubeMapPass(cmd,
                                 dynamic_cast<VulkanRHITexture*>(irradiance_texture.get()),
                                 env_format, irradiance_size, 1,
                                 irradiance_pipeline, env_cube_set,
                                 fullscreen_vertex_buffer, &views_to_destroy);
    ok = ok && RenderCubeMapPass(cmd,
                                 dynamic_cast<VulkanRHITexture*>(prefiltered_texture.get()),
                                 env_format, prefiltered_size, prefiltered_mip_levels,
                                 prefilter_pipeline, env_cube_set,
                                 fullscreen_vertex_buffer, &views_to_destroy);
    ok = ok && RenderTexture2DPass(cmd, brdf_lut_texture.get(), lut_format,
                                   brdf_lut_size, brdf_lut_size, brdf_pipeline,
                                   fullscreen_vertex_buffer);

    vkEndCommandBuffer(cmd);

    VkSubmitInfo submit_info{};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &cmd;
    if (ok && vkQueueSubmit(queue, 1, &submit_info, VK_NULL_HANDLE) == VK_SUCCESS) {
        vkQueueWaitIdle(queue);
    } else {
        LOG_ERROR("Failed to submit IBL bake commands");
        ok = false;
    }

    for (VkImageView view : views_to_destroy) {
        vkDestroyImageView(logical_device, view, nullptr);
    }
    vkFreeCommandBuffers(logical_device, command_pool, 1, &cmd);
    vmaDestroyBuffer(allocator, fullscreen_vertex_buffer, fullscreen_vertex_allocation);

    DestroyPipelineResource(logical_device, &equirect_pipeline);
    DestroyPipelineResource(logical_device, &irradiance_pipeline);
    DestroyPipelineResource(logical_device, &prefilter_pipeline);
    DestroyPipelineResource(logical_device, &brdf_pipeline);
    vkDestroyDescriptorPool(logical_device, descriptor_pool, nullptr);
    vkDestroyDescriptorSetLayout(logical_device, source_layout, nullptr);

    if (!ok) {
        return false;
    }

    out_result->skybox_texture = std::move(env_cube);
    out_result->skybox_sampler = std::move(env_sampler);
    out_result->skybox_size = env_cube_size;

    out_result->irradiance_texture = std::move(irradiance_texture);
    out_result->irradiance_sampler = CreateRHISampler(device, clamp_sampler_desc);
    out_result->irradiance_size = irradiance_size;

    out_result->prefiltered_texture = std::move(prefiltered_texture);
    out_result->prefiltered_sampler = CreateRHISampler(device, prefilter_sampler_desc);
    out_result->prefiltered_size = prefiltered_size;
    out_result->prefiltered_mip_levels = prefiltered_mip_levels;

    out_result->brdf_lut_texture = std::move(brdf_lut_texture);
    out_result->brdf_lut_sampler = CreateRHISampler(device, clamp_sampler_desc);
    out_result->brdf_lut_size = brdf_lut_size;

    LOG_INFO("IBL textures baked successfully on GPU");
    return true;
}

} // namespace leisure
