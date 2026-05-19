#include "vulkan_renderer.h"
#include "vulkan_shader_module.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <unordered_map>
#include <fstream>

namespace leisure {
    class VulkanRenderer::Impl {
    public:
        /**
         * @brief Constructs the implementation.
         */
        Impl() 
            : device_(nullptr)
            , swapchain_(nullptr)
            , logical_device_(VK_NULL_HANDLE)
            , graphics_queue_(VK_NULL_HANDLE)
            , next_shader_id_(1)
            , next_mesh_id_(1)
            , next_pipeline_id_(1) {
        }

        /**
         * @brief Destroys the implementation and frees resources.
         */
        ~Impl() {
            Cleanup();
        }

        /**
         * @brief Initializes the renderer.
         * 
         * @param device RHI device for resource creation.
         * @param swapchain Swapchain for presentation targets.
         * @return true if initialization succeeds.
         */
        bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
            device_ = device;
            swapchain_ = swapchain;
            
            // Get native Vulkan handles
            logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
            graphics_queue_ = static_cast<VkQueue>(device->GetNativeGraphicsQueue());
            
            // Create bindless descriptor set (for future use)
            if (!CreateBindlessDescriptorSet()) {
                SPDLOG_WARN("Failed to create bindless descriptor set (optional feature)");
                // Continue anyway as this is optional for basic rendering
            }
            
            SPDLOG_INFO("VulkanRenderer initialized successfully");
            return true;
        }

        /**
         * @brief Renders a frame (clears screen only).
         * 
         * Note: Actual drawing commands should be recorded by the application layer.
         * This method provides the basic render pass setup.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) {
            // Get native Vulkan command buffer handle for advanced operations
            VkCommandBuffer vk_cmd_buffer = static_cast<VkCommandBuffer>(
                command_buffer->GetNativeHandle());
            
            // Get image view and dimensions
            void* image_view = swapchain_->GetNativeImageView(image_index);
            uint32_t width = swapchain_->GetWidth();
            uint32_t height = swapchain_->GetHeight();
            
            // Begin dynamic rendering
            VkImageView vk_image_view = static_cast<VkImageView>(image_view);
            
            // Transition image layout from UNDEFINED to COLOR_ATTACHMENT_OPTIMAL using Synchronization2
            VkImageMemoryBarrier2 layout_barrier{};
            layout_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            layout_barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
            layout_barrier.srcAccessMask = 0;
            layout_barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            layout_barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            layout_barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            layout_barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            layout_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            layout_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            layout_barrier.image = static_cast<VkImage>(swapchain_->GetNativeImage(image_index));
            layout_barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            layout_barrier.subresourceRange.baseMipLevel = 0;
            layout_barrier.subresourceRange.levelCount = 1;
            layout_barrier.subresourceRange.baseArrayLayer = 0;
            layout_barrier.subresourceRange.layerCount = 1;
            
            VkDependencyInfo dependency_info{};
            dependency_info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dependency_info.imageMemoryBarrierCount = 1;
            dependency_info.pImageMemoryBarriers = &layout_barrier;
            
            vkCmdPipelineBarrier2(vk_cmd_buffer, &dependency_info);

            VkRenderingAttachmentInfo color_attachment{};
            color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_attachment.imageView = vk_image_view;
            color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color_attachment.clearValue.color = { { 0.1f, 0.1f, 0.2f, 1.0f } }; // Dark blue background
            
            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.flags = 0;
            rendering_info.renderArea.offset = {0, 0};
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.viewMask = 0;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachments = &color_attachment;
            
            vkCmdBeginRendering(vk_cmd_buffer, &rendering_info);
            
            // Set dynamic viewport and scissor
            VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = 0.0f;
            viewport.width = static_cast<float>(width);
            viewport.height = static_cast<float>(height);
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(vk_cmd_buffer, 0, 1, &viewport);
            
            VkRect2D scissor{};
            scissor.offset = {0, 0};
            scissor.extent = {width, height};
            vkCmdSetScissor(vk_cmd_buffer, 0, 1, &scissor);
            
            // Process all pending draw calls
            for (const auto& draw_call : pending_draws_) {
                DrawSingleObject(vk_cmd_buffer, draw_call);
            }
            
            // Clear pending draws after processing
            pending_draws_.clear();
            
            // End dynamic rendering
            vkCmdEndRendering(vk_cmd_buffer);
            
            // Transition image layout from COLOR_ATTACHMENT_OPTIMAL to PRESENT_SRC_KHR using Synchronization2
            VkImageMemoryBarrier2 present_barrier{};
            present_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            present_barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            present_barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            present_barrier.dstStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
            present_barrier.dstAccessMask = 0;
            present_barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            present_barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            present_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            present_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            present_barrier.image = static_cast<VkImage>(swapchain_->GetNativeImage(image_index));
            present_barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            present_barrier.subresourceRange.baseMipLevel = 0;
            present_barrier.subresourceRange.levelCount = 1;
            present_barrier.subresourceRange.baseArrayLayer = 0;
            present_barrier.subresourceRange.layerCount = 1;
            
            VkDependencyInfo present_dependency{};
            present_dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            present_dependency.imageMemoryBarrierCount = 1;
            present_dependency.pImageMemoryBarriers = &present_barrier;
            
            vkCmdPipelineBarrier2(vk_cmd_buffer, &present_dependency);

            return true;
        }

        /**
         * @brief Flushes pending draw calls and clears the queue.
         * 
         * This should be called after application's render callback to process
         * any new draw calls submitted during the callback.
         */
        void FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) {
            if (pending_draws_.empty()) {
                return;
            }
            
            VkCommandBuffer vk_cmd_buffer = static_cast<VkCommandBuffer>(
                command_buffer->GetNativeHandle());
            
            // Get image view and dimensions
            void* image_view = swapchain_->GetNativeImageView(image_index);
            uint32_t width = swapchain_->GetWidth();
            uint32_t height = swapchain_->GetHeight();
            
            // Transition layout: PRESENT_SRC → COLOR_ATTACHMENT (for additional rendering)
            VkImageMemoryBarrier2 barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
            barrier.srcAccessMask = 0;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = static_cast<VkImage>(swapchain_->GetNativeImage(image_index));
            barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = 1;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = 1;
            
            VkDependencyInfo dep_info{};
            dep_info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dep_info.imageMemoryBarrierCount = 1;
            dep_info.pImageMemoryBarriers = &barrier;
            
            vkCmdPipelineBarrier2(vk_cmd_buffer, &dep_info);
            
            // Begin rendering again
            VkImageView vk_image_view = static_cast<VkImageView>(image_view);
            VkRenderingAttachmentInfo color_attachment{};
            color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_attachment.imageView = vk_image_view;
            color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;  // Load existing content
            color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            
            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.renderArea.offset = {0, 0};
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachments = &color_attachment;
            
            vkCmdBeginRendering(vk_cmd_buffer, &rendering_info);
            
            // Set viewport and scissor
            VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = 0.0f;
            viewport.width = static_cast<float>(width);
            viewport.height = static_cast<float>(height);
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(vk_cmd_buffer, 0, 1, &viewport);
            
            VkRect2D scissor{};
            scissor.offset = {0, 0};
            scissor.extent = {width, height};
            vkCmdSetScissor(vk_cmd_buffer, 0, 1, &scissor);
            
            // Process new draw calls
            for (const auto& draw_call : pending_draws_) {
                DrawSingleObject(vk_cmd_buffer, draw_call);
            }
            
            // Clear pending draws
            pending_draws_.clear();
            
            // End rendering
            vkCmdEndRendering(vk_cmd_buffer);
            
            // Transition back to PRESENT_SRC
            barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
            barrier.dstAccessMask = 0;
            
            vkCmdPipelineBarrier2(vk_cmd_buffer, &dep_info);
        }

        /**
         * @brief Waits for all GPU operations to complete.
         */
        void WaitIdle() {
            if (logical_device_ != VK_NULL_HANDLE) {
                vkDeviceWaitIdle(logical_device_);
            }
        }

        /**
         * @brief Cleans up all renderer resources.
         */
        void Cleanup() {
            if (logical_device_ == VK_NULL_HANDLE) {
                return;
            }
            
            // Destroy all pipelines
            for (auto& [handle, resource] : pipelines_) {
                vkDestroyPipeline(logical_device_, resource.pipeline, nullptr);
                vkDestroyPipelineLayout(logical_device_, resource.layout, nullptr);
            }
            pipelines_.clear();
            
            // Destroy all meshes
            VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
            for (auto& [handle, resource] : meshes_) {
                vmaDestroyBuffer(allocator, resource.vertex_buffer, resource.vertex_allocation);
                if (resource.index_buffer != VK_NULL_HANDLE) {
                    vmaDestroyBuffer(allocator, resource.index_buffer, resource.index_allocation);
                }
            }
            meshes_.clear();
            
            // Destroy all shaders
            for (auto& [handle, resource] : shaders_) {
                vkDestroyShaderModule(logical_device_, resource.module, nullptr);
            }
            shaders_.clear();
            
            // Destroy bindless descriptor set and pool
            if (descriptor_set_ != VK_NULL_HANDLE) {
                vkFreeDescriptorSets(logical_device_, descriptor_pool_, 1, &descriptor_set_);
                descriptor_set_ = VK_NULL_HANDLE;
            }
            if (descriptor_pool_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(logical_device_, descriptor_pool_, nullptr);
                descriptor_pool_ = VK_NULL_HANDLE;
            }
            if (descriptor_set_layout_ != VK_NULL_HANDLE) {
                vkDestroyDescriptorSetLayout(logical_device_, descriptor_set_layout_, nullptr);
                descriptor_set_layout_ = VK_NULL_HANDLE;
            }
            
            // Clear pending draws
            pending_draws_.clear();
            
            logical_device_ = VK_NULL_HANDLE;
            graphics_queue_ = VK_NULL_HANDLE;
            device_ = nullptr;
            swapchain_ = nullptr;
        }

    private:

        /**
         * @brief Creates a bindless descriptor set for texture arrays.
         * 
         * @return true if descriptor set creation succeeds.
         */
        bool CreateBindlessDescriptorSet() {
            // Descriptor set layout binding with variable count
            VkDescriptorSetLayoutBinding binding{};
            binding.binding = 0;
            binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            binding.descriptorCount = MAX_BINDLESS_TEXTURES;
            binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
            
            // Enable variable descriptor count flag
            VkDescriptorBindingFlags binding_flags = VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT |
                                                     VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                                     VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
            
            VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags_info{};
            binding_flags_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
            binding_flags_info.bindingCount = 1;
            binding_flags_info.pBindingFlags = &binding_flags;
            
            VkDescriptorSetLayoutCreateInfo layout_info{};
            layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            layout_info.pNext = &binding_flags_info;
            layout_info.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
            layout_info.bindingCount = 1;
            layout_info.pBindings = &binding;
            
            if (vkCreateDescriptorSetLayout(logical_device_, &layout_info, nullptr, &descriptor_set_layout_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create bindless descriptor set layout");
                return false;
            }
            
            // Create descriptor pool with UPDATE_AFTER_BIND and FREE_DESCRIPTOR_SET flags
            VkDescriptorPoolSize pool_size{};
            pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            pool_size.descriptorCount = MAX_BINDLESS_TEXTURES;
            
            VkDescriptorPoolCreateInfo pool_info{};
            pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT | 
                             VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
            pool_info.maxSets = 1;
            pool_info.poolSizeCount = 1;
            pool_info.pPoolSizes = &pool_size;
            
            if (vkCreateDescriptorPool(logical_device_, &pool_info, nullptr, &descriptor_pool_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create bindless descriptor pool");
                vkDestroyDescriptorSetLayout(logical_device_, descriptor_set_layout_, nullptr);
                return false;
            }
            
            // Allocate descriptor set with variable count
            uint32_t variable_counts = MAX_BINDLESS_TEXTURES;
            VkDescriptorSetVariableDescriptorCountAllocateInfo variable_count_info{};
            variable_count_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
            variable_count_info.descriptorSetCount = 1;
            variable_count_info.pDescriptorCounts = &variable_counts;
            
            VkDescriptorSetAllocateInfo alloc_info{};
            alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            alloc_info.pNext = &variable_count_info;
            alloc_info.descriptorPool = descriptor_pool_;
            alloc_info.descriptorSetCount = 1;
            alloc_info.pSetLayouts = &descriptor_set_layout_;
            
            if (vkAllocateDescriptorSets(logical_device_, &alloc_info, &descriptor_set_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to allocate bindless descriptor set");
                vkDestroyDescriptorPool(logical_device_, descriptor_pool_, nullptr);
                vkDestroyDescriptorSetLayout(logical_device_, descriptor_set_layout_, nullptr);
                return false;
            }
            
            SPDLOG_DEBUG("Bindless descriptor set created with capacity for {} textures", MAX_BINDLESS_TEXTURES);
            return true;
        }

    public:
        // ========== Resource Management Implementation ==========

        bool CompileShaderToSPIRV(const std::string& file_path, const std::string& entry_point, std::vector<char>& spirv_code) {
            // Generate output path
            std::string output_path = "/tmp/shader_" + std::to_string(std::hash<std::string>{}(file_path)) + ".spv";
            
            // Build slangc command
            std::string slangc_path = "/Users/bytedance/VulkanSDK/1.4.341.1/macOS/bin/slangc";
            std::string cmd = slangc_path + " \"" + file_path + 
                             "\" -target spirv -entry " + entry_point + 
                             " -o \"" + output_path + "\"";
            
            SPDLOG_INFO("Compiling shader: {} -> {}", file_path, output_path);
            
            // Execute compilation
            int result = system(cmd.c_str());
            if (result != 0) {
                SPDLOG_ERROR("Failed to compile shader: {} (exit code: {})", file_path, result);
                return false;
            }
            
            // Read compiled SPIR-V
            std::ifstream file(output_path, std::ios::ate | std::ios::binary);
            if (!file.is_open()) {
                SPDLOG_ERROR("Failed to read compiled shader: {}", output_path);
                return false;
            }
            
            size_t file_size = static_cast<size_t>(file.tellg());
            spirv_code.resize(file_size);
            file.seekg(0);
            file.read(spirv_code.data(), file_size);
            file.close();
            
            SPDLOG_INFO("Shader compiled successfully: {} bytes", file_size);
            return true;
        }

        ShaderHandle LoadShader(const std::string& file_path, const std::string& entry_point) {
            std::vector<char> spirv_code;
            if (!CompileShaderToSPIRV(file_path, entry_point, spirv_code)) {
                return INVALID_SHADER;
            }
            
            VkShaderModuleCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            create_info.codeSize = spirv_code.size();
            create_info.pCode = reinterpret_cast<const uint32_t*>(spirv_code.data());
            
            VkShaderModule shader_module;
            if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create shader module: {}", file_path);
                return INVALID_SHADER;
            }
            
            ShaderHandle handle = next_shader_id_++;
            shaders_[handle] = ShaderResource{.module = shader_module, .source_path = file_path, .entry_point = entry_point};
            SPDLOG_DEBUG("Shader loaded: {} (handle={})", file_path, handle);
            return handle;
        }

        void DestroyShader(ShaderHandle shader) {
            auto it = shaders_.find(shader);
            if (it != shaders_.end()) {
                vkDestroyShaderModule(logical_device_, it->second.module, nullptr);
                shaders_.erase(it);
            }
        }

        MeshHandle CreateMesh(const MeshData& mesh_data) {
            if (mesh_data.vertices.empty()) {
                return INVALID_MESH;
            }
            
            VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
            VkBuffer vertex_buffer = VK_NULL_HANDLE;
            VmaAllocation vertex_allocation = VK_NULL_HANDLE;
            
            VkDeviceSize vertex_buffer_size = sizeof(Vertex) * mesh_data.vertices.size();
            VkBufferCreateInfo buffer_info{};
            buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer_info.size = vertex_buffer_size;
            buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            
            VmaAllocationCreateInfo alloc_info{};
            alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
            
            if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info, &vertex_buffer, &vertex_allocation, nullptr) != VK_SUCCESS) {
                return INVALID_MESH;
            }
            
            void* data;
            vmaMapMemory(allocator, vertex_allocation, &data);
            memcpy(data, mesh_data.vertices.data(), static_cast<size_t>(vertex_buffer_size));
            vmaUnmapMemory(allocator, vertex_allocation);
            
            VkBuffer index_buffer = VK_NULL_HANDLE;
            VmaAllocation index_allocation = VK_NULL_HANDLE;
            uint32_t index_count = 0;
            
            if (!mesh_data.indices.empty()) {
                VkDeviceSize index_buffer_size = sizeof(uint32_t) * mesh_data.indices.size();
                buffer_info.size = index_buffer_size;
                buffer_info.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
                
                if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info, &index_buffer, &index_allocation, nullptr) == VK_SUCCESS) {
                    vmaMapMemory(allocator, index_allocation, &data);
                    memcpy(data, mesh_data.indices.data(), static_cast<size_t>(index_buffer_size));
                    vmaUnmapMemory(allocator, index_allocation);
                    index_count = static_cast<uint32_t>(mesh_data.indices.size());
                }
            }
            
            MeshHandle handle = next_mesh_id_++;
            meshes_[handle] = MeshResource{
                .vertex_buffer = vertex_buffer, .vertex_allocation = vertex_allocation,
                .index_buffer = index_buffer, .index_allocation = index_allocation,
                .vertex_count = static_cast<uint32_t>(mesh_data.vertices.size()), .index_count = index_count
            };
            return handle;
        }

        void DestroyMesh(MeshHandle mesh) {
            auto it = meshes_.find(mesh);
            if (it != meshes_.end()) {
                VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
                vmaDestroyBuffer(allocator, it->second.vertex_buffer, it->second.vertex_allocation);
                if (it->second.index_buffer != VK_NULL_HANDLE) {
                    vmaDestroyBuffer(allocator, it->second.index_buffer, it->second.index_allocation);
                }
                meshes_.erase(it);
            }
        }

        PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) {
            auto vs_it = shaders_.find(vertex_shader);
            auto fs_it = shaders_.find(fragment_shader);
            if (vs_it == shaders_.end() || fs_it == shaders_.end()) {
                return INVALID_PIPELINE;
            }
            
            VkPipelineShaderStageCreateInfo shader_stages[2]{};
            shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            shader_stages[0].module = vs_it->second.module;
            shader_stages[0].pName = vs_it->second.entry_point.c_str();
            
            shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            shader_stages[1].module = fs_it->second.module;
            shader_stages[1].pName = fs_it->second.entry_point.c_str();
            
            VkVertexInputBindingDescription binding_desc{};
            binding_desc.binding = 0;
            binding_desc.stride = sizeof(Vertex);
            binding_desc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
            
            VkVertexInputAttributeDescription attr_desc[4]{};
            attr_desc[0].binding = 0; attr_desc[0].location = 0; attr_desc[0].format = VK_FORMAT_R32G32B32_SFLOAT; attr_desc[0].offset = offsetof(Vertex, position);
            attr_desc[1].binding = 0; attr_desc[1].location = 1; attr_desc[1].format = VK_FORMAT_R32G32B32_SFLOAT; attr_desc[1].offset = offsetof(Vertex, color);
            attr_desc[2].binding = 0; attr_desc[2].location = 2; attr_desc[2].format = VK_FORMAT_R32G32_SFLOAT; attr_desc[2].offset = offsetof(Vertex, texcoord);
            attr_desc[3].binding = 0; attr_desc[3].location = 3; attr_desc[3].format = VK_FORMAT_R32G32B32_SFLOAT; attr_desc[3].offset = offsetof(Vertex, normal);
            
            VkPipelineVertexInputStateCreateInfo vertex_input{};
            vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            vertex_input.vertexBindingDescriptionCount = 1;
            vertex_input.pVertexBindingDescriptions = &binding_desc;
            vertex_input.vertexAttributeDescriptionCount = 4;
            vertex_input.pVertexAttributeDescriptions = attr_desc;
            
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
            rasterizer.lineWidth = 1.0f;
            rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
            rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
            
            VkPipelineMultisampleStateCreateInfo multisampling{};
            multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            
            VkPipelineColorBlendAttachmentState color_blend_attachment{};
            color_blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            
            VkPipelineColorBlendStateCreateInfo color_blending{};
            color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            color_blending.attachmentCount = 1;
            color_blending.pAttachments = &color_blend_attachment;
            
            VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamic_state{};
            dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
            dynamic_state.dynamicStateCount = 2;
            dynamic_state.pDynamicStates = dynamic_states;
            
            VkPushConstantRange push_constant_range{};
            push_constant_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
            push_constant_range.offset = 0;
            push_constant_range.size = sizeof(glm::mat4);
            
            VkPipelineLayoutCreateInfo pipeline_layout_info{};
            pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            pipeline_layout_info.pushConstantRangeCount = 1;
            pipeline_layout_info.pPushConstantRanges = &push_constant_range;
            
            VkPipelineLayout pipeline_layout;
            if (vkCreatePipelineLayout(logical_device_, &pipeline_layout_info, nullptr, &pipeline_layout) != VK_SUCCESS) {
                return INVALID_PIPELINE;
            }
            
            VkFormat color_format = VK_FORMAT_B8G8R8A8_SRGB;
            VkPipelineRenderingCreateInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachmentFormats = &color_format;
            
            VkGraphicsPipelineCreateInfo pipeline_info{};
            pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            pipeline_info.pNext = &rendering_info;
            pipeline_info.stageCount = 2;
            pipeline_info.pStages = shader_stages;
            pipeline_info.pVertexInputState = &vertex_input;
            pipeline_info.pInputAssemblyState = &input_assembly;
            pipeline_info.pViewportState = &viewport_state;
            pipeline_info.pRasterizationState = &rasterizer;
            pipeline_info.pMultisampleState = &multisampling;
            pipeline_info.pColorBlendState = &color_blending;
            pipeline_info.pDynamicState = &dynamic_state;
            pipeline_info.layout = pipeline_layout;
            
            VkPipeline pipeline;
            if (vkCreateGraphicsPipelines(logical_device_, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline) != VK_SUCCESS) {
                vkDestroyPipelineLayout(logical_device_, pipeline_layout, nullptr);
                return INVALID_PIPELINE;
            }
            
            PipelineHandle handle = next_pipeline_id_++;
            pipelines_[handle] = PipelineResource{.pipeline = pipeline, .layout = pipeline_layout, .vertex_shader = vertex_shader, .fragment_shader = fragment_shader};
            return handle;
        }

        void DestroyPipeline(PipelineHandle pipeline) {
            auto it = pipelines_.find(pipeline);
            if (it != pipelines_.end()) {
                vkDestroyPipeline(logical_device_, it->second.pipeline, nullptr);
                vkDestroyPipelineLayout(logical_device_, it->second.layout, nullptr);
                pipelines_.erase(it);
            }
        }

        void SubmitDraw(const DrawCall& draw_call) {
            pending_draws_.push_back(draw_call);
        }

        /**
         * @brief Draws a single object (mesh with pipeline and transform).
         */
        void DrawSingleObject(VkCommandBuffer cmd_buffer, const DrawCall& draw_call) {
            // Validate pipeline
            auto pipeline_it = pipelines_.find(draw_call.pipeline);
            if (pipeline_it == pipelines_.end()) {
                SPDLOG_WARN("Invalid pipeline handle: {}", draw_call.pipeline);
                return;
            }
            
            const auto& pipeline_resource = pipeline_it->second;
            
            // Validate mesh
            auto mesh_it = meshes_.find(draw_call.mesh);
            if (mesh_it == meshes_.end()) {
                SPDLOG_WARN("Invalid mesh handle: {}", draw_call.mesh);
                return;
            }
            
            const auto& mesh_resource = mesh_it->second;
            
            // Bind pipeline
            vkCmdBindPipeline(cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_resource.pipeline);
            
            // Bind vertex buffer
            VkDeviceSize offsets[] = {0};
            vkCmdBindVertexBuffers(cmd_buffer, 0, 1, &mesh_resource.vertex_buffer, offsets);
            
            // Push model matrix as constant
            vkCmdPushConstants(cmd_buffer, pipeline_resource.layout,
                              VK_SHADER_STAGE_VERTEX_BIT,
                              0, sizeof(glm::mat4), &draw_call.transform.GetLocalMatrix());
            
            // Draw (indexed or non-indexed)
            if (mesh_resource.index_count > 0) {
                // Bind index buffer first
                vkCmdBindIndexBuffer(cmd_buffer, mesh_resource.index_buffer, 0, VK_INDEX_TYPE_UINT32);
                vkCmdDrawIndexed(cmd_buffer, mesh_resource.index_count, 1, 0, 0, 0);
            } else {
                vkCmdDraw(cmd_buffer, mesh_resource.vertex_count, 1, 0, 0);
            }
        }

    private:

        IRHIDevice* device_ = nullptr;
        IRHISwapchain* swapchain_ = nullptr;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkQueue graphics_queue_ = VK_NULL_HANDLE;
        std::unique_ptr<VulkanShaderModule> vertex_shader_;
        std::unique_ptr<VulkanShaderModule> fragment_shader_;
        VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
        VkPipeline graphics_pipeline_ = VK_NULL_HANDLE;
        VkBuffer vertex_buffer_ = VK_NULL_HANDLE;
        VmaAllocation vertex_allocation_ = VK_NULL_HANDLE;
        uint32_t vertex_count_ = 0;
        
        // Bindless descriptor resources (for future use)
        VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
        VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
        VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
        static constexpr uint32_t MAX_BINDLESS_TEXTURES = 1024;  // Maximum bindless textures
        
        // Resource management
        struct ShaderResource {
            VkShaderModule module = VK_NULL_HANDLE;
            std::string source_path;
            std::string entry_point;
        };
        
        struct MeshResource {
            VkBuffer vertex_buffer = VK_NULL_HANDLE;
            VmaAllocation vertex_allocation = VK_NULL_HANDLE;
            VkBuffer index_buffer = VK_NULL_HANDLE;
            VmaAllocation index_allocation = VK_NULL_HANDLE;
            uint32_t vertex_count = 0;
            uint32_t index_count = 0;
        };
        
        struct PipelineResource {
            VkPipeline pipeline = VK_NULL_HANDLE;
            VkPipelineLayout layout = VK_NULL_HANDLE;
            ShaderHandle vertex_shader = INVALID_SHADER;
            ShaderHandle fragment_shader = INVALID_SHADER;
        };
        
        std::unordered_map<ShaderHandle, ShaderResource> shaders_;
        std::unordered_map<MeshHandle, MeshResource> meshes_;
        std::unordered_map<PipelineHandle, PipelineResource> pipelines_;
        
        uint32_t next_shader_id_;
        uint32_t next_mesh_id_;
        uint32_t next_pipeline_id_;
        
        // Pending draw calls for current frame
        std::vector<DrawCall> pending_draws_;

    };

    VulkanRenderer::VulkanRenderer() 
        : impl_(std::make_unique<Impl>()) {
    }

    VulkanRenderer::~VulkanRenderer() = default;

    bool VulkanRenderer::Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
        return impl_->Initialize(device, swapchain);
    }

    bool VulkanRenderer::RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        return impl_->RenderFrame(command_buffer, image_index);
    }

    void VulkanRenderer::FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        impl_->FlushDrawCalls(command_buffer, image_index);
    }

    void VulkanRenderer::WaitIdle() {
        impl_->WaitIdle();
    }

    void VulkanRenderer::Cleanup() {
        impl_->Cleanup();
    }

    ShaderHandle VulkanRenderer::LoadShader(const std::string& file_path, const std::string& entry_point) {
        return impl_->LoadShader(file_path, entry_point);
    }

    MeshHandle VulkanRenderer::CreateMesh(const MeshData& mesh_data) {
        return impl_->CreateMesh(mesh_data);
    }

    PipelineHandle VulkanRenderer::CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) {
        return impl_->CreateGraphicsPipeline(vertex_shader, fragment_shader);
    }

    void VulkanRenderer::SubmitDraw(const DrawCall& draw_call) {
        impl_->SubmitDraw(draw_call);
    }

    void VulkanRenderer::DestroyShader(ShaderHandle shader) {
        impl_->DestroyShader(shader);
    }

    void VulkanRenderer::DestroyMesh(MeshHandle mesh) {
        impl_->DestroyMesh(mesh);
    }

    void VulkanRenderer::DestroyPipeline(PipelineHandle pipeline) {
        impl_->DestroyPipeline(pipeline);
    }
}
