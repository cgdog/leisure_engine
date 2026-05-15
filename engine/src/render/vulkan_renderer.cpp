#include "vulkan_renderer.h"
#include "vulkan_shader_module.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>

#include <vk_mem_alloc.h>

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
            , pipeline_layout_(VK_NULL_HANDLE)
            , graphics_pipeline_(VK_NULL_HANDLE)
            , vertex_buffer_(VK_NULL_HANDLE)
            , vertex_allocation_(VK_NULL_HANDLE)
            , vertex_count_(0) {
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
            
            // Create bindless descriptor set
            if (!CreateBindlessDescriptorSet()) {
                SPDLOG_ERROR("Failed to create bindless descriptor set");
                return false;
            }
            
            // Load shaders
            if (!LoadShaders()) {
                SPDLOG_ERROR("Failed to load shaders");
                return false;
            }
            
            // Create graphics pipeline
            if (!CreateGraphicsPipeline()) {
                SPDLOG_ERROR("Failed to create graphics pipeline");
                return false;
            }
            
            // Create vertex buffer (simple triangle)
            if (!CreateVertexBuffer()) {
                SPDLOG_ERROR("Failed to create vertex buffer");
                return false;
            }
            
            SPDLOG_INFO("VulkanRenderer initialized successfully with bindless descriptors");
            return true;
        }

        /**
         * @brief Renders a frame.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        /**
         * @brief Renders a frame with triangle drawing.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) {
            // Begin command buffer recording
            if (!command_buffer->Begin()) {
                SPDLOG_ERROR("Failed to begin command buffer");
                return false;
            }
            
            // Get native Vulkan command buffer handle for advanced operations
            VkCommandBuffer vk_cmd_buffer = static_cast<VkCommandBuffer>(
                command_buffer->GetNativeHandle());
            
            // Get image view and dimensions
            void* image_view = swapchain_->GetNativeImageView(image_index);
            uint32_t width = swapchain_->GetWidth();
            uint32_t height = swapchain_->GetHeight();
            
            // SPDLOG_DEBUG("Rendering frame: image_index={}, size={}x{}", image_index, width, height);
            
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
            
            // Set dynamic viewport and scissor (required by pipeline)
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
            
            // Bind graphics pipeline
            VkPipeline vk_pipeline = static_cast<VkPipeline>(graphics_pipeline_);
            vkCmdBindPipeline(vk_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_pipeline);
            
            // Bind bindless descriptor set
            vkCmdBindDescriptorSets(vk_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, 
                                   pipeline_layout_, 0, 1, &descriptor_set_, 0, nullptr);
            
            // Bind vertex buffer
            VkDeviceSize offsets[] = {0};
            vkCmdBindVertexBuffers(vk_cmd_buffer, 0, 1, &vertex_buffer_, offsets);
            
            // SPDLOG_DEBUG("Drawing {} vertices", vertex_count_);
            
            // Draw triangle
            vkCmdDraw(vk_cmd_buffer, vertex_count_, 1, 0, 0);
            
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

            // End command buffer recording
            if (!command_buffer->End()) {
                SPDLOG_ERROR("Failed to end command buffer");
                return false;
            }
            
            // SPDLOG_DEBUG("Frame rendering completed");
            return true;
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
            
            // Get VMA allocator
            VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
            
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
            
            // Destroy shaders
            vertex_shader_.reset();
            fragment_shader_.reset();
            
            // Destroy vertex buffer with VMA
            if (vertex_buffer_ != VK_NULL_HANDLE) {
                vmaDestroyBuffer(allocator, vertex_buffer_, vertex_allocation_);
                vertex_buffer_ = VK_NULL_HANDLE;
                vertex_allocation_ = VK_NULL_HANDLE;
            }
            
            // Destroy graphics pipeline
            if (graphics_pipeline_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(logical_device_, graphics_pipeline_, nullptr);
                graphics_pipeline_ = VK_NULL_HANDLE;
            }
            
            // Destroy pipeline layout
            if (pipeline_layout_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(logical_device_, pipeline_layout_, nullptr);
                pipeline_layout_ = VK_NULL_HANDLE;
            }
            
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

        /**
         * @brief Loads vertex and fragment shaders.
         * 
         * @return true if shader loading succeeds.
         */
        bool LoadShaders() {
            // Use absolute path to ensure shader files are found
            std::string shader_dir = "/Users/bytedance/Code/cg/leisure_engine/shaders/";
            
            // Load vertex shader
            vertex_shader_ = std::make_unique<VulkanShaderModule>(device_);
            if (!vertex_shader_->LoadFromFile(shader_dir + "triangle.vert.slang", "main")) {
                SPDLOG_ERROR("Failed to load vertex shader");
                return false;
            }
            
            // Load fragment shader
            fragment_shader_ = std::make_unique<VulkanShaderModule>(device_);
            if (!fragment_shader_->LoadFromFile(shader_dir + "triangle.frag.slang", "main")) {
                SPDLOG_ERROR("Failed to load fragment shader");
                return false;
            }
            
            SPDLOG_INFO("Shaders loaded successfully");
            return true;
        }

        /**
         * @brief Creates a graphics pipeline with loaded shaders.
         * 
         * @return true if pipeline creation succeeds.
         */
        bool CreateGraphicsPipeline() {
            // Shader stages
            VkPipelineShaderStageCreateInfo shader_stages[2] = {};
            
            // Vertex shader stage
            shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            shader_stages[0].module = static_cast<VkShaderModule>(vertex_shader_->GetNativeHandle());
            shader_stages[0].pName = vertex_shader_->GetEntryPoint().c_str();
            
            // Fragment shader stage
            shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            shader_stages[1].module = static_cast<VkShaderModule>(fragment_shader_->GetNativeHandle());
            shader_stages[1].pName = fragment_shader_->GetEntryPoint().c_str();
            
            // Vertex input state (position + color)
            VkVertexInputBindingDescription binding_description{};
            binding_description.binding = 0;
            binding_description.stride = sizeof(float) * 6; // 3 position + 3 color
            binding_description.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
            
            VkVertexInputAttributeDescription attribute_descriptions[2] = {};
            
            // Position attribute
            attribute_descriptions[0].binding = 0;
            attribute_descriptions[0].location = 0;
            attribute_descriptions[0].format = VK_FORMAT_R32G32B32_SFLOAT;
            attribute_descriptions[0].offset = 0;
            
            // Color attribute
            attribute_descriptions[1].binding = 0;
            attribute_descriptions[1].location = 1;
            attribute_descriptions[1].format = VK_FORMAT_R32G32B32_SFLOAT;
            attribute_descriptions[1].offset = sizeof(float) * 3;
            
            VkPipelineVertexInputStateCreateInfo vertex_input_info{};
            vertex_input_info.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            vertex_input_info.vertexBindingDescriptionCount = 1;
            vertex_input_info.pVertexBindingDescriptions = &binding_description;
            vertex_input_info.vertexAttributeDescriptionCount = 2;
            vertex_input_info.pVertexAttributeDescriptions = attribute_descriptions;
            
            // Input assembly state
            VkPipelineInputAssemblyStateCreateInfo input_assembly{};
            input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
            input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            input_assembly.primitiveRestartEnable = VK_FALSE;
            
            // Viewport state
            VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = 0.0f;
            viewport.width = static_cast<float>(swapchain_->GetWidth());
            viewport.height = static_cast<float>(swapchain_->GetHeight());
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            
            VkRect2D scissor{};
            scissor.offset = {0, 0};
            scissor.extent = {swapchain_->GetWidth(), swapchain_->GetHeight()};
            
            VkPipelineViewportStateCreateInfo viewport_state{};
            viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
            viewport_state.viewportCount = 1;
            viewport_state.pViewports = &viewport;
            viewport_state.scissorCount = 1;
            viewport_state.pScissors = &scissor;
            
            // Rasterization state
            VkPipelineRasterizationStateCreateInfo rasterizer{};
            rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            rasterizer.depthClampEnable = VK_FALSE;
            rasterizer.rasterizerDiscardEnable = VK_FALSE;
            rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
            rasterizer.lineWidth = 1.0f;
            rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
            rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
            rasterizer.depthBiasEnable = VK_FALSE;
            
            // Multisample state
            VkPipelineMultisampleStateCreateInfo multisampling{};
            multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
            multisampling.sampleShadingEnable = VK_FALSE;
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            
            // Color blend state
            VkPipelineColorBlendAttachmentState color_blend_attachment{};
            color_blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | 
                                                   VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            color_blend_attachment.blendEnable = VK_FALSE;
            
            VkPipelineColorBlendStateCreateInfo color_blending{};
            color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            color_blending.logicOpEnable = VK_FALSE;
            color_blending.attachmentCount = 1;
            color_blending.pAttachments = &color_blend_attachment;
            
            // Dynamic state
            VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamic_state{};
            dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
            dynamic_state.dynamicStateCount = 2;
            dynamic_state.pDynamicStates = dynamic_states;
            
            // Pipeline layout with bindless descriptor set
            VkPipelineLayoutCreateInfo pipeline_layout_info{};
            pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            pipeline_layout_info.setLayoutCount = 1;
            pipeline_layout_info.pSetLayouts = &descriptor_set_layout_;
            
            if (vkCreatePipelineLayout(logical_device_, &pipeline_layout_info, nullptr, &pipeline_layout_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create pipeline layout");
                return false;
            }
            
            // Graphics pipeline create info (using dynamic rendering)
            VkFormat color_format = VK_FORMAT_B8G8R8A8_SRGB; // Common swapchain format
            
            VkPipelineRenderingCreateInfo pipeline_rendering_create_info{};
            pipeline_rendering_create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
            pipeline_rendering_create_info.colorAttachmentCount = 1;
            pipeline_rendering_create_info.pColorAttachmentFormats = &color_format;

            VkGraphicsPipelineCreateInfo pipeline_info{};
            pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            pipeline_info.pNext = &pipeline_rendering_create_info;
            pipeline_info.stageCount = 2;
            pipeline_info.pStages = shader_stages;
            pipeline_info.pVertexInputState = &vertex_input_info;
            pipeline_info.pInputAssemblyState = &input_assembly;
            pipeline_info.pViewportState = &viewport_state;
            pipeline_info.pRasterizationState = &rasterizer;
            pipeline_info.pMultisampleState = &multisampling;
            pipeline_info.pColorBlendState = &color_blending;
            pipeline_info.pDynamicState = &dynamic_state;
            pipeline_info.layout = pipeline_layout_;
            pipeline_info.renderPass = VK_NULL_HANDLE; // Using dynamic rendering
            pipeline_info.subpass = 0;
            
            if (vkCreateGraphicsPipelines(logical_device_, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &graphics_pipeline_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create graphics pipeline");
                vkDestroyPipelineLayout(logical_device_, pipeline_layout_, nullptr);
                return false;
            }
            
            SPDLOG_INFO("Graphics pipeline created successfully");
            return true;
        }

        /**
         * @brief Creates a vertex buffer with a simple triangle using VMA.
         * 
         * @return true if vertex buffer creation succeeds.
         */
        bool CreateVertexBuffer() {
            // Define triangle vertices (position + color)
            struct Vertex {
                float pos[3];
                float color[3];
            };
            
            std::vector<Vertex> vertices = {
                {{0.0f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}},  // Bottom center - Red
                {{0.5f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}},   // Top right - Green
                {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}}   // Top left - Blue
            };
            
            vertex_count_ = static_cast<uint32_t>(vertices.size());
            VkDeviceSize buffer_size = sizeof(vertices[0]) * vertex_count_;
            
            // Get VMA allocator from device
            VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
            
            // Create buffer with VMA
            VkBufferCreateInfo buffer_info{};
            buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer_info.size = buffer_size;
            buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            
            VmaAllocationCreateInfo alloc_info{};
            alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
            
            if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info, 
                               &vertex_buffer_, &vertex_allocation_, nullptr) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create vertex buffer with VMA");
                return false;
            }
            
            // Map and copy vertex data
            void* data;
            if (vmaMapMemory(allocator, vertex_allocation_, &data) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to map vertex buffer memory");
                return false;
            }
            
            memcpy(data, vertices.data(), static_cast<size_t>(buffer_size));
            vmaUnmapMemory(allocator, vertex_allocation_);
            
            SPDLOG_DEBUG("Vertex buffer created with VMA: {} vertices", vertex_count_);
            return true;
        }

        /**
         * @brief Finds suitable memory type index.
         * 
         * @param type_filter Bitmask of acceptable memory types.
         * @param properties Required memory properties.
         * @return uint32_t Memory type index.
         */
        uint32_t FindMemoryType(uint32_t type_filter, VkMemoryPropertyFlags properties) {
            VkPhysicalDevice physical_device = static_cast<VkPhysicalDevice>(
                device_->GetNativePhysicalDevice());
            
            VkPhysicalDeviceMemoryProperties mem_properties;
            vkGetPhysicalDeviceMemoryProperties(physical_device, &mem_properties);
            
            for (uint32_t i = 0; i < mem_properties.memoryTypeCount; i++) {
                if ((type_filter & (1 << i)) && 
                    (mem_properties.memoryTypes[i].propertyFlags & properties) == properties) {
                    return i;
                }
            }
            
            SPDLOG_ERROR("Failed to find suitable memory type");
            return 0;
        }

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
        
        // Bindless descriptor resources
        VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
        VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
        VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
        static constexpr uint32_t MAX_BINDLESS_TEXTURES = 1024;  // Maximum bindless textures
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

    void VulkanRenderer::WaitIdle() {
        impl_->WaitIdle();
    }

    void VulkanRenderer::Cleanup() {
        impl_->Cleanup();
    }
}
