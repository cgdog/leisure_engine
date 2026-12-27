#include "vulkan_rhi_pipeline.h"

#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_device.h"
#include "vulkan_rhi_conversions.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_object.h"
#include "vulkan_rhi_shader.h"

#include <algorithm>
#include <vector>

#include <leisure/core/logger.h>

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
    }
    return VK_COMPARE_OP_LESS;
}

VkBlendFactor ToVkBlendFactor(RHIBlendFactor factor) {
    switch (factor) {
        case RHIBlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
        case RHIBlendFactor::One: return VK_BLEND_FACTOR_ONE;
        case RHIBlendFactor::SourceColor: return VK_BLEND_FACTOR_SRC_COLOR;
        case RHIBlendFactor::OneMinusSourceColor:
            return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case RHIBlendFactor::DestinationColor: return VK_BLEND_FACTOR_DST_COLOR;
        case RHIBlendFactor::OneMinusDestinationColor:
            return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case RHIBlendFactor::SourceAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
        case RHIBlendFactor::OneMinusSourceAlpha:
            return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case RHIBlendFactor::DestinationAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
        case RHIBlendFactor::OneMinusDestinationAlpha:
            return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkBlendOp ToVkBlendOp(RHIBlendOp op) {
    switch (op) {
        case RHIBlendOp::Add: return VK_BLEND_OP_ADD;
        case RHIBlendOp::Subtract: return VK_BLEND_OP_SUBTRACT;
        case RHIBlendOp::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
        case RHIBlendOp::Min: return VK_BLEND_OP_MIN;
        case RHIBlendOp::Max: return VK_BLEND_OP_MAX;
    }
    return VK_BLEND_OP_ADD;
}

VkFrontFace ToVkFrontFace(uint32_t front_face) {
    // Engine and Vulkan front-face enums use opposite numeric values.
    return front_face == FrontFace::Clockwise ?
        VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
}

VkFormat ToVkAttachmentFormat(RHIFormat format) {
    switch (format) {
        case RHIFormat::B8G8R8A8_SRGB: return VK_FORMAT_B8G8R8A8_SRGB;
        case RHIFormat::B8G8R8A8_UNORM: return VK_FORMAT_B8G8R8A8_UNORM;
        case RHIFormat::R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
        case RHIFormat::R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_SRGB;
        case RHIFormat::R16G16B16A16_SFLOAT:
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        case RHIFormat::R32_SFLOAT: return VK_FORMAT_R32_SFLOAT;
        case RHIFormat::R32G32_SFLOAT: return VK_FORMAT_R32G32_SFLOAT;
        case RHIFormat::D32_SFLOAT: return VK_FORMAT_D32_SFLOAT;
        default: return VK_FORMAT_UNDEFINED;
    }
}

VkFormat ToVkAttributeFormat(RHIFormat format) {
    switch (format) {
        case RHIFormat::R32G32B32A32_UINT:
            return VK_FORMAT_R32G32B32A32_UINT;
        case RHIFormat::R32G32B32A32_SFLOAT:
            return VK_FORMAT_R32G32B32A32_SFLOAT;
        case RHIFormat::R32G32B32_SFLOAT:
            return VK_FORMAT_R32G32B32_SFLOAT;
        case RHIFormat::R32G32_SFLOAT:
            return VK_FORMAT_R32G32_SFLOAT;
        case RHIFormat::R32_SFLOAT:
            return VK_FORMAT_R32_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

VkShaderModule GetShaderModule(IRHIShader* shader) {
    auto* vulkan_shader = AsVulkan<VulkanRHIShader>(shader);
    return vulkan_shader && vulkan_shader->IsValid() ?
        vulkan_shader->NativeShaderModule() : VK_NULL_HANDLE;
}

}  // namespace

bool VulkanRHIPipeline::CreateDescriptorSetLayouts(
    const RHIPipelineDesc& desc) {
  uint32_t max_set = 0;
  const bool has_descriptors = !desc.bind_group_bindings.empty();
  for (const auto& binding : desc.bind_group_bindings) {
      max_set = std::max(max_set, binding.set);
  }

  std::vector<VkDescriptorSetLayout> set_layouts;
  if (has_descriptors) {
      std::vector<std::vector<VkDescriptorSetLayoutBinding>> bindings_by_set(max_set + 1);
      for (const auto& binding : desc.bind_group_bindings) {
          VkDescriptorSetLayoutBinding vk_binding{};
          vk_binding.binding = binding.binding;
          vk_binding.descriptorType = ToVkDescriptorType(binding.descriptor_type);
          vk_binding.descriptorCount = binding.descriptor_count;
          vk_binding.stageFlags = ToVkShaderStages(binding.stage_flags);
          bindings_by_set[binding.set].push_back(vk_binding);
      }

      descriptor_set_layouts_.resize(max_set + 1, VK_NULL_HANDLE);
      set_layouts.resize(max_set + 1, VK_NULL_HANDLE);
      for (uint32_t set = 0; set <= max_set; ++set) {
          VkDescriptorSetLayoutCreateInfo layout_info{};
          layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
          layout_info.bindingCount =
              static_cast<uint32_t>(bindings_by_set[set].size());
          layout_info.pBindings = bindings_by_set[set].empty() ?
              nullptr : bindings_by_set[set].data();
          if (vkCreateDescriptorSetLayout(logical_device_, &layout_info, nullptr,
                                          &descriptor_set_layouts_[set]) != VK_SUCCESS) {
              LOG_ERROR("Failed to create descriptor set layout {}", set);
              return false;
          }
          set_layouts[set] = descriptor_set_layouts_[set];
      }
  }
  return true;
}

bool VulkanRHIPipeline::CreatePipelineLayout(const RHIPipelineDesc& desc) {
  const auto &set_layouts = descriptor_set_layouts_;
  VkPushConstantRange push_range{};
  if (desc.transient_shader_data_size > 0) {
      push_range.stageFlags =
          ToVkShaderStages(desc.transient_shader_data_stage_flags);
      if (push_range.stageFlags == 0) {
          push_range.stageFlags = bind_point_ == RHIPipelineBindPoint::Compute ?
              VK_SHADER_STAGE_COMPUTE_BIT :
              VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
      }
      push_range.offset = 0;
      push_range.size = desc.transient_shader_data_size;
  }

  VkPipelineLayoutCreateInfo pipeline_layout_info{};
  pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = static_cast<uint32_t>(set_layouts.size());
  pipeline_layout_info.pSetLayouts =
      set_layouts.empty() ? nullptr : set_layouts.data();
  if (desc.transient_shader_data_size > 0) {
      pipeline_layout_info.pushConstantRangeCount = 1;
      pipeline_layout_info.pPushConstantRanges = &push_range;
  }
  if (vkCreatePipelineLayout(logical_device_, &pipeline_layout_info, nullptr,
                             &pipeline_layout_) != VK_SUCCESS) {
      LOG_ERROR("Failed to create pipeline layout");
      return false;
  }
  return true;
}

bool VulkanRHIPipeline::CreateComputePipeline(const RHIPipelineDesc& desc) {
  const VkShaderModule compute_module = GetShaderModule(desc.compute_shader);
  if (compute_module == VK_NULL_HANDLE) {
    LOG_ERROR("Invalid compute shader");
    return false;
  }

  VkPipelineShaderStageCreateInfo stage{};
  stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  stage.module = compute_module;
  stage.pName = "main";

  VkComputePipelineCreateInfo pipeline_info{};
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage = stage;
  pipeline_info.layout = pipeline_layout_;
  if (vkCreateComputePipelines(logical_device_, VK_NULL_HANDLE, 1,
                               &pipeline_info, nullptr,
                               &pipeline_) != VK_SUCCESS) {
    LOG_ERROR("Failed to create compute pipeline");
    return false;
  }
  return true;
}

bool VulkanRHIPipeline::CreateGraphicsPipeline(
    const RHIPipelineDesc& desc) {
  std::vector<VkPipelineShaderStageCreateInfo> shader_stages;
  if (!BuildGraphicsShaderStages(desc, shader_stages)) {
    return false;
  }
  std::vector<VkVertexInputBindingDescription> binding_descs;
  std::vector<VkVertexInputAttributeDescription> attribute_descs;
  VkPipelineVertexInputStateCreateInfo vertex_input{};
  if (!BuildVertexInputState(desc, binding_descs, attribute_descs,
                             vertex_input)) {
    return false;
  }
  VkPipelineInputAssemblyStateCreateInfo input_assembly{};
  BuildInputAssemblyState(desc, input_assembly);
  VkPipelineViewportStateCreateInfo viewport_state{};
  VkPipelineRasterizationStateCreateInfo rasterizer{};
  VkPipelineMultisampleStateCreateInfo multisampling{};
  BuildRasterizationState(desc, viewport_state, rasterizer, multisampling);
  std::vector<VkPipelineColorBlendAttachmentState> blend_attachments;
  VkPipelineColorBlendStateCreateInfo color_blending{};
  BuildColorBlendState(desc, blend_attachments, color_blending);
  std::vector<VkDynamicState> dynamic_states;
  VkPipelineDynamicStateCreateInfo dynamic_state{};
  BuildDynamicState(desc, dynamic_states, dynamic_state);
  VkPipelineDepthStencilStateCreateInfo depth_stencil{};
  BuildDepthStencilState(desc, depth_stencil);
  std::vector<VkFormat> color_formats;
  VkPipelineRenderingCreateInfo rendering_info{};
  if (!BuildRenderingInfo(desc, color_formats, rendering_info)) {
    return false;
  }

  VkGraphicsPipelineCreateInfo pipeline_info{};
  pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  pipeline_info.pNext = &rendering_info;
  pipeline_info.stageCount = static_cast<uint32_t>(shader_stages.size());
  pipeline_info.pStages = shader_stages.data();
  pipeline_info.pVertexInputState = &vertex_input;
  pipeline_info.pInputAssemblyState = &input_assembly;
  pipeline_info.pViewportState = &viewport_state;
  pipeline_info.pRasterizationState = &rasterizer;
  pipeline_info.pMultisampleState = &multisampling;
  pipeline_info.pDepthStencilState = &depth_stencil;
  pipeline_info.pColorBlendState = &color_blending;
  pipeline_info.pDynamicState = &dynamic_state;
  pipeline_info.layout = pipeline_layout_;
  if (vkCreateGraphicsPipelines(logical_device_, VK_NULL_HANDLE, 1,
                                &pipeline_info, nullptr, &pipeline_) != VK_SUCCESS) {
    LOG_ERROR("Failed to create graphics pipeline");
    return false;
  }
  return true;
}

VulkanRHIPipeline::VulkanRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc) {
    auto* vulkan_device = static_cast<VulkanRHIDevice*>(device);
    logical_device_ = vulkan_device->NativeDevice();
    bind_point_ = desc.compute_shader ?
        RHIPipelineBindPoint::Compute : RHIPipelineBindPoint::Graphics;

    if (!ValidatePushConstantLimit(vulkan_device, desc)) {
        return;
    }

    if (!CreateDescriptorSetLayouts(desc) || !CreatePipelineLayout(desc)) {
        return;
    }
    if (bind_point_ == RHIPipelineBindPoint::Compute) {
        (void)CreateComputePipeline(desc);
        return;
    }

    (void)CreateGraphicsPipeline(desc);
}

void VulkanRHIPipeline::BuildDynamicState(
    const RHIPipelineDesc& desc,
    std::vector<VkDynamicState>& dynamic_states,
    VkPipelineDynamicStateCreateInfo& dynamic_state) const {
    if (desc.dynamic_states & DynamicState::Viewport) {
        dynamic_states.push_back(VK_DYNAMIC_STATE_VIEWPORT);
    }
    if (desc.dynamic_states & DynamicState::Scissor) {
        dynamic_states.push_back(VK_DYNAMIC_STATE_SCISSOR);
    }
    dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.dynamicStateCount = static_cast<uint32_t>(dynamic_states.size());
    dynamic_state.pDynamicStates =
        dynamic_states.empty() ? nullptr : dynamic_states.data();

}

void VulkanRHIPipeline::BuildDepthStencilState(
    const RHIPipelineDesc& desc,
    VkPipelineDepthStencilStateCreateInfo& depth_stencil) const {
    depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth_stencil.depthTestEnable = desc.depth_test_enable ? VK_TRUE : VK_FALSE;
    depth_stencil.depthWriteEnable = desc.depth_write_enable ? VK_TRUE : VK_FALSE;
    depth_stencil.depthCompareOp = ToVkCompareOp(desc.depth_compare_op);

}

bool VulkanRHIPipeline::BuildRenderingInfo(
    const RHIPipelineDesc& desc,
    std::vector<VkFormat>& color_formats,
    VkPipelineRenderingCreateInfo& rendering_info) const {
    const VkFormat depth_format = ToVkAttachmentFormat(desc.depth_attachment_format);
    color_formats.reserve(desc.color_attachments.size());
    for (const RHIColorAttachmentDesc& attachment : desc.color_attachments) {
        const VkFormat format = ToVkAttachmentFormat(attachment.format);
        if (format == VK_FORMAT_UNDEFINED) {
            LOG_ERROR("Unsupported Vulkan color attachment format {}",
                      RHIFormatName(attachment.format));
            return false;
        }
        color_formats.push_back(format);
    }
    rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering_info.colorAttachmentCount =
        static_cast<uint32_t>(color_formats.size());
    rendering_info.pColorAttachmentFormats =
        color_formats.empty() ? nullptr : color_formats.data();
    rendering_info.depthAttachmentFormat = depth_format;

    return true;
}

bool VulkanRHIPipeline::ValidatePushConstantLimit(
    VulkanRHIDevice* vulkan_device, const RHIPipelineDesc& desc) const {
    if (desc.transient_shader_data_size > 0) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(vulkan_device->NativePhysicalDevice(),
                                      &properties);
        if (desc.transient_shader_data_size >
            properties.limits.maxPushConstantsSize) {
            LOG_ERROR("Vulkan transient shader data size {} exceeds device "
                      "push-constant limit {}",
                      desc.transient_shader_data_size,
                      properties.limits.maxPushConstantsSize);
            return false;
        }
    }

    return true;
}

bool VulkanRHIPipeline::BuildGraphicsShaderStages(
    const RHIPipelineDesc& desc,
    std::vector<VkPipelineShaderStageCreateInfo>& shader_stages) const {
    const VkShaderModule vertex_module = GetShaderModule(desc.vertex_shader);
    const VkShaderModule fragment_module = GetShaderModule(desc.fragment_shader);
    if (vertex_module == VK_NULL_HANDLE ||
        (!desc.color_attachments.empty() &&
         fragment_module == VK_NULL_HANDLE)) {
        LOG_ERROR("Invalid shaders for graphics pipeline creation");
        return false;
    }

    VkPipelineShaderStageCreateInfo vertex_stage{};
    vertex_stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    vertex_stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    vertex_stage.module = vertex_module;
    vertex_stage.pName = "main";
    shader_stages.push_back(vertex_stage);
    if (fragment_module != VK_NULL_HANDLE) {
        VkPipelineShaderStageCreateInfo fragment_stage{};
        fragment_stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        fragment_stage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        fragment_stage.module = fragment_module;
        fragment_stage.pName = "main";
        shader_stages.push_back(fragment_stage);
    }

    return true;
}

bool VulkanRHIPipeline::BuildVertexInputState(
    const RHIPipelineDesc& desc,
    std::vector<VkVertexInputBindingDescription>& binding_descs,
    std::vector<VkVertexInputAttributeDescription>& attribute_descs,
    VkPipelineVertexInputStateCreateInfo& vertex_input) const {
    binding_descs.resize(desc.vertex_bindings.size());
    for (size_t i = 0; i < desc.vertex_bindings.size(); ++i) {
        binding_descs[i].binding = desc.vertex_bindings[i].binding;
        binding_descs[i].stride = desc.vertex_bindings[i].stride;
        binding_descs[i].inputRate =
            static_cast<VkVertexInputRate>(desc.vertex_bindings[i].input_rate);
    }

    attribute_descs.resize(desc.vertex_attributes.size());
    for (size_t i = 0; i < desc.vertex_attributes.size(); ++i) {
        const auto& attribute = desc.vertex_attributes[i];
        auto& vk_attribute = attribute_descs[i];
        vk_attribute.location = attribute.location;
        vk_attribute.binding = attribute.binding;
        vk_attribute.offset = attribute.offset;
        vk_attribute.format = ToVkAttributeFormat(attribute.format);
        if (vk_attribute.format == VK_FORMAT_UNDEFINED) {
            LOG_ERROR("Unsupported Vulkan vertex attribute format {}",
                      RHIFormatName(attribute.format));
            return false;
        }
    }

    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount =
        static_cast<uint32_t>(binding_descs.size());
    vertex_input.pVertexBindingDescriptions =
        binding_descs.empty() ? nullptr : binding_descs.data();
    vertex_input.vertexAttributeDescriptionCount =
        static_cast<uint32_t>(attribute_descs.size());
    vertex_input.pVertexAttributeDescriptions =
        attribute_descs.empty() ? nullptr : attribute_descs.data();

    return true;
}

void VulkanRHIPipeline::BuildInputAssemblyState(
    const RHIPipelineDesc& desc,
    VkPipelineInputAssemblyStateCreateInfo& input_assembly) const {
    input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    switch (desc.topology) {
        case Topology::LineList:
            input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
            break;
        case Topology::PointList:
            input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
            break;
        default:
            input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            break;
    }

}

void VulkanRHIPipeline::BuildRasterizationState(
    const RHIPipelineDesc& desc,
    VkPipelineViewportStateCreateInfo& viewport_state,
    VkPipelineRasterizationStateCreateInfo& rasterizer,
    VkPipelineMultisampleStateCreateInfo& multisampling) const {
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = desc.viewport_count;
    viewport_state.scissorCount = desc.scissor_count;

    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = static_cast<VkPolygonMode>(desc.polygon_mode);
    rasterizer.cullMode = static_cast<VkCullModeFlags>(desc.cull_mode);
    rasterizer.frontFace = ToVkFrontFace(desc.front_face);
    rasterizer.lineWidth = desc.line_width;

    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    switch (desc.sample_count) {
        case 2:
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_2_BIT;
            break;
        case 4:
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_4_BIT;
            break;
        case 8:
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_8_BIT;
            break;
        default:
            multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            break;
    }

}

void VulkanRHIPipeline::BuildColorBlendState(
    const RHIPipelineDesc& desc,
    std::vector<VkPipelineColorBlendAttachmentState>& blend_attachments,
    VkPipelineColorBlendStateCreateInfo& color_blending) const {
    blend_attachments.reserve(desc.color_attachments.size());
    for (const RHIColorAttachmentDesc& attachment : desc.color_attachments) {
        VkPipelineColorBlendAttachmentState native{};
        native.colorWriteMask = attachment.write_mask;
        native.blendEnable = attachment.blend_enable ? VK_TRUE : VK_FALSE;
        native.srcColorBlendFactor =
            ToVkBlendFactor(attachment.source_color_blend_factor);
        native.dstColorBlendFactor =
            ToVkBlendFactor(attachment.destination_color_blend_factor);
        native.colorBlendOp = ToVkBlendOp(attachment.color_blend_op);
        native.srcAlphaBlendFactor =
            ToVkBlendFactor(attachment.source_alpha_blend_factor);
        native.dstAlphaBlendFactor =
            ToVkBlendFactor(attachment.destination_alpha_blend_factor);
        native.alphaBlendOp = ToVkBlendOp(attachment.alpha_blend_op);
        blend_attachments.push_back(native);
    }
    color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    color_blending.attachmentCount =
        static_cast<uint32_t>(blend_attachments.size());
    color_blending.pAttachments =
        blend_attachments.empty() ? nullptr : blend_attachments.data();

}

VulkanRHIPipeline::~VulkanRHIPipeline() {
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(logical_device_, pipeline_, nullptr);
    }
    if (pipeline_layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(logical_device_, pipeline_layout_, nullptr);
    }
    for (VkDescriptorSetLayout layout : descriptor_set_layouts_) {
        if (layout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(logical_device_, layout, nullptr);
        }
    }
}

VkDescriptorSetLayout VulkanRHIPipeline::NativeDescriptorSetLayout(
    uint32_t set_index) const {
    return set_index < descriptor_set_layouts_.size() ?
        descriptor_set_layouts_[set_index] : VK_NULL_HANDLE;
}

}  // namespace leisure
