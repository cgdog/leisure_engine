#include "vulkan_rhi_pipeline.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_shader.h"
#include "leisure/rhi/rhi_constants.h"
#include <spdlog/spdlog.h>
#include <algorithm>

namespace leisure {
    namespace {
        VkCompareOp ToVkCompareOp(RHIDepthCompareOp op) {
            switch (op) {
                case RHIDepthCompareOp::Never: return VK_COMPARE_OP_NEVER;
                case RHIDepthCompareOp::Less: return VK_COMPARE_OP_LESS;
                case RHIDepthCompareOp::Equal: return VK_COMPARE_OP_EQUAL;
                case RHIDepthCompareOp::LessOrEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
                case RHIDepthCompareOp::Greater: return VK_COMPARE_OP_GREATER;
                case RHIDepthCompareOp::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
                case RHIDepthCompareOp::GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
                case RHIDepthCompareOp::Always: return VK_COMPARE_OP_ALWAYS;
                default: return VK_COMPARE_OP_LESS;
            }
        }

        VkShaderStageFlags ToVkShaderStages(uint32_t stage_flags) {
            VkShaderStageFlags vk_stage_flags = 0;
            if (stage_flags & 0x1) vk_stage_flags |= VK_SHADER_STAGE_VERTEX_BIT;
            if (stage_flags & 0x2) vk_stage_flags |= VK_SHADER_STAGE_FRAGMENT_BIT;
            return vk_stage_flags == 0 ? VK_SHADER_STAGE_FRAGMENT_BIT : vk_stage_flags;
        }

        VkFrontFace ToVkFrontFace(uint32_t front_face) {
            // Engine and Vulkan front-face enums use opposite numeric values.
            if (front_face == FrontFace::Clockwise) {
                return VK_FRONT_FACE_CLOCKWISE;
            }
            return VK_FRONT_FACE_COUNTER_CLOCKWISE;
        }
    }

    VulkanRHIPipeline::VulkanRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc) {
        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
        
        // Get shader modules
        VkShaderModule vs_module = VK_NULL_HANDLE;
        VkShaderModule fs_module = VK_NULL_HANDLE;
        
        if (desc.vertex_shader) {
            auto* vulkan_vs = dynamic_cast<VulkanRHIShader*>(desc.vertex_shader);
            if (vulkan_vs) {
                vs_module = static_cast<VkShaderModule>(vulkan_vs->GetNativeHandle());
            }
        }
        
        if (desc.fragment_shader) {
            auto* vulkan_fs = dynamic_cast<VulkanRHIShader*>(desc.fragment_shader);
            if (vulkan_fs) {
                fs_module = static_cast<VkShaderModule>(vulkan_fs->GetNativeHandle());
            }
        }
        
        if (vs_module == VK_NULL_HANDLE || fs_module == VK_NULL_HANDLE) {
            SPDLOG_ERROR("Invalid shaders for pipeline creation");
            return;
        }
        
        // Shader stages
        VkPipelineShaderStageCreateInfo shader_stages[2]{};
        shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shader_stages[0].module = vs_module;
        shader_stages[0].pName = "main";
        
        shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shader_stages[1].module = fs_module;
        shader_stages[1].pName = "main";
        
        // Vertex input
        std::vector<VkVertexInputBindingDescription> binding_descs(desc.vertex_bindings.size());
        for (size_t i = 0; i < desc.vertex_bindings.size(); ++i) {
            binding_descs[i].binding = desc.vertex_bindings[i].binding;
            binding_descs[i].stride = desc.vertex_bindings[i].stride;
            binding_descs[i].inputRate = static_cast<VkVertexInputRate>(desc.vertex_bindings[i].input_rate);
        }
        
        std::vector<VkVertexInputAttributeDescription> attr_descs(desc.vertex_attributes.size());
        for (size_t i = 0; i < desc.vertex_attributes.size(); ++i) {
            attr_descs[i].location = desc.vertex_attributes[i].location;
            attr_descs[i].binding = desc.vertex_attributes[i].binding;
            switch (desc.vertex_attributes[i].format) {
                case static_cast<uint32_t>(Format::R32G32B32A32_SFLOAT):
                    attr_descs[i].format = VK_FORMAT_R32G32B32A32_SFLOAT;
                    break;
                case static_cast<uint32_t>(Format::R32G32B32_SFLOAT):
                    attr_descs[i].format = VK_FORMAT_R32G32B32_SFLOAT;
                    break;
                case static_cast<uint32_t>(Format::R32G32_SFLOAT):
                    attr_descs[i].format = VK_FORMAT_R32G32_SFLOAT;
                    break;
                case static_cast<uint32_t>(Format::R32_SFLOAT):
                    attr_descs[i].format = VK_FORMAT_R32_SFLOAT;
                    break;
                default:
                    SPDLOG_WARN("Unmapped vertex attribute format {} - defaulting to R32G32B32_SFLOAT", desc.vertex_attributes[i].format);
                    attr_descs[i].format = VK_FORMAT_R32G32B32_SFLOAT;
                    break;
            }
            attr_descs[i].offset = desc.vertex_attributes[i].offset;
        }
        
        VkPipelineVertexInputStateCreateInfo vertex_input{};
        vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex_input.vertexBindingDescriptionCount = static_cast<uint32_t>(binding_descs.size());
        vertex_input.pVertexBindingDescriptions = binding_descs.data();
        vertex_input.vertexAttributeDescriptionCount = static_cast<uint32_t>(attr_descs.size());
        vertex_input.pVertexAttributeDescriptions = attr_descs.data();
        
        // Input assembly
        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        switch (desc.topology) {
            case Topology::TriangleList:
                input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
                break;
            case Topology::LineList:
                input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
                break;
            case Topology::PointList:
                input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
                break;
            default:
                SPDLOG_WARN("Unmapped pipeline topology {} - defaulting to TRIANGLE_LIST", desc.topology);
                input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
                break;
        }
        
        // Viewport state
        VkPipelineViewportStateCreateInfo viewport_state{};
        viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport_state.viewportCount = desc.viewport_count;
        viewport_state.scissorCount = desc.scissor_count;
        
        // Rasterization
        VkPipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.polygonMode = static_cast<VkPolygonMode>(desc.polygon_mode);
        rasterizer.lineWidth = desc.line_width;
        rasterizer.cullMode = static_cast<VkCullModeFlags>(desc.cull_mode);
        rasterizer.frontFace = ToVkFrontFace(desc.front_face);
        
        // Multisampling
        VkPipelineMultisampleStateCreateInfo multisampling{};
        multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        
        // Color blend
        VkPipelineColorBlendAttachmentState color_blend_attachment{};
        color_blend_attachment.colorWriteMask = desc.color_write_mask;
        
        VkPipelineColorBlendStateCreateInfo color_blending{};
        color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        color_blending.attachmentCount = 1;
        color_blending.pAttachments = &color_blend_attachment;
        
        // Dynamic states
        std::vector<VkDynamicState> dynamic_states;
        if (desc.dynamic_states & 0x1) dynamic_states.push_back(VK_DYNAMIC_STATE_VIEWPORT);
        if (desc.dynamic_states & 0x2) dynamic_states.push_back(VK_DYNAMIC_STATE_SCISSOR);
        
        VkPipelineDynamicStateCreateInfo dynamic_state{};
        dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic_state.dynamicStateCount = static_cast<uint32_t>(dynamic_states.size());
        dynamic_state.pDynamicStates = dynamic_states.data();
        
        // Descriptor set layouts
        uint32_t max_set = 0;
        bool has_descriptors = !desc.descriptor_bindings.empty();
        for (const auto& binding : desc.descriptor_bindings) {
            max_set = std::max(max_set, binding.set);
        }

        std::vector<VkDescriptorSetLayout> set_layouts;
        if (has_descriptors) {
            std::vector<std::vector<VkDescriptorSetLayoutBinding>> bindings_by_set(max_set + 1);
            for (const auto& binding : desc.descriptor_bindings) {
                VkDescriptorSetLayoutBinding vk_binding{};
                vk_binding.binding = binding.binding;
                switch (binding.descriptor_type) {
                    case RHIDescriptorType::CombinedImageSampler:
                        vk_binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                        break;
                    case RHIDescriptorType::UniformBuffer:
                        vk_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                        break;
                    case RHIDescriptorType::StorageBuffer:
                        vk_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                        break;
                    default:
                        vk_binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                        break;
                }
                vk_binding.descriptorCount = binding.descriptor_count;
                vk_binding.stageFlags = ToVkShaderStages(binding.stage_flags);
                bindings_by_set[binding.set].push_back(vk_binding);
            }

            descriptor_set_layouts_.resize(max_set + 1, VK_NULL_HANDLE);
            set_layouts.resize(max_set + 1, VK_NULL_HANDLE);
            for (uint32_t set = 0; set <= max_set; ++set) {
                VkDescriptorSetLayoutCreateInfo set_layout_info{};
                set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
                set_layout_info.bindingCount = static_cast<uint32_t>(bindings_by_set[set].size());
                set_layout_info.pBindings = bindings_by_set[set].empty() ? nullptr : bindings_by_set[set].data();

                if (vkCreateDescriptorSetLayout(logical_device_, &set_layout_info, nullptr,
                                                &descriptor_set_layouts_[set]) != VK_SUCCESS) {
                    SPDLOG_ERROR("Failed to create descriptor set layout {}", set);
                    descriptor_set_layouts_[set] = VK_NULL_HANDLE;
                    return;
                }
                set_layouts[set] = descriptor_set_layouts_[set];
            }

            descriptor_set_layout_ = descriptor_set_layouts_.empty() ? VK_NULL_HANDLE : descriptor_set_layouts_[0];
        }
        
        // Push constants
        VkPushConstantRange push_constant_range{};
        if (desc.push_constant_size > 0) {
            push_constant_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            push_constant_range.offset = 0;
            push_constant_range.size = desc.push_constant_size;
        }
        
        VkPipelineLayoutCreateInfo pipeline_layout_info{};
        pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pipeline_layout_info.setLayoutCount = static_cast<uint32_t>(set_layouts.size());
        pipeline_layout_info.pSetLayouts = set_layouts.empty() ? nullptr : set_layouts.data();
        if (desc.push_constant_size > 0) {
            pipeline_layout_info.pushConstantRangeCount = 1;
            pipeline_layout_info.pPushConstantRanges = &push_constant_range;
        }
        
        if (vkCreatePipelineLayout(logical_device_, &pipeline_layout_info, nullptr, &pipeline_layout_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create pipeline layout");
            return;
        }
        
        // Pipeline rendering info (for dynamic rendering)
        VkPipelineRenderingCreateInfo rendering_info{};
        rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        
        VkFormat color_format = VK_FORMAT_UNDEFINED;
        if (desc.color_attachment_format == Format::B8G8R8A8_SRGB) {
            color_format = VK_FORMAT_B8G8R8A8_SRGB;
        } else if (desc.color_attachment_format == Format::B8G8R8A8_UNORM) {
            color_format = VK_FORMAT_B8G8R8A8_UNORM;
        } else {
            SPDLOG_ERROR("Unsupported color attachment format: {}", desc.color_attachment_format);
            return;
        }
        
        rendering_info.colorAttachmentCount = 1;
        rendering_info.pColorAttachmentFormats = &color_format;

        // Depth-stencil format for dynamic rendering
        VkFormat depth_format = VK_FORMAT_D32_SFLOAT;
        rendering_info.depthAttachmentFormat = depth_format;

        // Depth-stencil state
        VkPipelineDepthStencilStateCreateInfo depth_stencil{};
        depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth_stencil.depthTestEnable = desc.depth_test_enable ? VK_TRUE : VK_FALSE;
        depth_stencil.depthWriteEnable = desc.depth_write_enable ? VK_TRUE : VK_FALSE;
        depth_stencil.depthCompareOp = ToVkCompareOp(desc.depth_compare_op);
        depth_stencil.depthBoundsTestEnable = VK_FALSE;
        depth_stencil.stencilTestEnable = VK_FALSE;
        depth_stencil.minDepthBounds = 0.0f;
        depth_stencil.maxDepthBounds = 1.0f;

        // Create pipeline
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
        pipeline_info.pDepthStencilState = &depth_stencil;
        pipeline_info.pColorBlendState = &color_blending;
        pipeline_info.pDynamicState = &dynamic_state;
        pipeline_info.layout = pipeline_layout_;
        pipeline_info.renderPass = VK_NULL_HANDLE;  // Using dynamic rendering
        
        if (vkCreateGraphicsPipelines(logical_device_, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create graphics pipeline");
            vkDestroyPipelineLayout(logical_device_, pipeline_layout_, nullptr);
            pipeline_layout_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIPipeline::~VulkanRHIPipeline() {
        if (logical_device_ != VK_NULL_HANDLE) {
            for (auto layout : descriptor_set_layouts_) {
                if (layout != VK_NULL_HANDLE) {
                    vkDestroyDescriptorSetLayout(logical_device_, layout, nullptr);
                }
            }
            descriptor_set_layouts_.clear();
            descriptor_set_layout_ = VK_NULL_HANDLE;
        }
        if (pipeline_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyPipeline(logical_device_, pipeline_, nullptr);
            pipeline_ = VK_NULL_HANDLE;
        }
        if (pipeline_layout_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(logical_device_, pipeline_layout_, nullptr);
            pipeline_layout_ = VK_NULL_HANDLE;
        }
    }

    void* VulkanRHIPipeline::GetNativeDescriptorSetLayout(uint32_t set_index) const {
        if (set_index >= descriptor_set_layouts_.size()) {
            return nullptr;
        }
        return descriptor_set_layouts_[set_index];
    }
}
