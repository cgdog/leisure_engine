#include "leisure/render/local_shadow_map.h"

#include "leisure/core/material.h"
#include "leisure/render/frame_data.h"
#include "leisure/render/material.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

namespace leisure {
namespace {

Vec3 SafeDirection(const Vec3& direction,
                        const Vec3& fallback) {
    return Dot(direction, direction) > 0.00001f ?
        Normalize(direction) : fallback;
}

Vec3 SafeUp(const Vec3& direction, const Vec3& requested_up) {
    Vec3 up = Dot(requested_up, requested_up) > 0.00001f ?
        Normalize(requested_up) : Vec3(0.0f, 1.0f, 0.0f);
    if (std::abs(Dot(up, direction)) > 0.96f) {
        up = std::abs(direction.y) > 0.96f ?
            Vec3(0.0f, 0.0f, 1.0f) :
            Vec3(0.0f, 1.0f, 0.0f);
    }
    return up;
}

std::vector<DrawCall> CollectShadowCasters(
    const RenderFrameData& frame_data, LayerMask caster_layer_mask) {
    if (caster_layer_mask == kAllLayers) {
        return frame_data.draws;
    }

    std::vector<DrawCall> draws;
    draws.reserve(frame_data.draws.size());
    for (const DrawCall& draw : frame_data.draws) {
        if ((draw.layer_mask & caster_layer_mask) != 0) {
            draws.push_back(draw);
        }
    }
    return draws;
}

}  // namespace

LocalShadowMap::~LocalShadowMap() {
    Cleanup();
}

bool LocalShadowMap::Initialize(
    IRHIDevice* device, IRenderer* renderer,
    const std::string& depth_vertex_shader,
    const LocalShadowConfig& config, uint32_t frames_in_flight) {
    Cleanup();
    if (!device || !renderer) return false;
    device_ = device;
    renderer_ = renderer;
    config_ = config;
    config_.max_layers = std::clamp(
        config_.max_layers, 1u, kMaxLocalShadowLayers);

    depth_texture_ = CreateRHITextureArray(
        device_, config_.resolution, config_.resolution, config_.max_layers,
        RHITextureFormat::D32_SFLOAT,
        RHITextureUsage::DepthAttachment | RHITextureUsage::Sampled);
    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter = RHISamplerFilter::Nearest;
    sampler_desc.mag_filter = RHISamplerFilter::Nearest;
    sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
    depth_sampler_ = CreateRHISampler(device_, sampler_desc);
    if (!depth_texture_ || !depth_sampler_) {
        LOG_ERROR("Failed to create local shadow resources");
        Cleanup();
        return false;
    }

    texture_handle_ = renderer_->RegisterTexture(
        depth_texture_.get(), depth_sampler_.get());
    data_buffer_handles_.resize(std::max(1u, frames_in_flight), INVALID_BUFFER);
    for (BufferHandle& handle : data_buffer_handles_) {
        handle = renderer_->CreateBuffer(
            sizeof(GPUData), RHIBufferUsage::Uniform, &gpu_data_);
    }
    current_data_buffer_handle_ = data_buffer_handles_.front();
    const bool buffers_valid = std::all_of(
        data_buffer_handles_.begin(), data_buffer_handles_.end(),
        [](BufferHandle handle) { return handle != INVALID_BUFFER; });

    depth_shader_ = renderer_->LoadShader(depth_vertex_shader, "main");
    GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = depth_shader_;
    pipeline_desc.fragment_shader = INVALID_SHADER;
    pipeline_desc.color_attachment_count = 0;
    pipeline_desc.color_write_mask = 0;
    pipeline_desc.depth_attachment_format = Format::D32_SFLOAT;
    pipeline_desc.cull_mode = CullMode::Back;
    pipeline_desc.depth_test_enable = true;
    pipeline_desc.depth_write_enable = true;
    pipeline_desc.depth_compare_op = DepthCompareOp::LessOrEqual;
    depth_pipeline_ = renderer_->CreateGraphicsPipeline(pipeline_desc);

    if (texture_handle_ == INVALID_TEXTURE || !buffers_valid ||
        depth_shader_ == INVALID_SHADER ||
        depth_pipeline_ == INVALID_PIPELINE) {
        LOG_ERROR("Failed to initialize local shadow map");
        Cleanup();
        return false;
    }
    return true;
}

void LocalShadowMap::Cleanup() {
    if (renderer_) {
        if (depth_pipeline_ != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(depth_pipeline_);
        }
        if (depth_shader_ != INVALID_SHADER) {
            renderer_->DestroyShader(depth_shader_);
        }
        if (texture_handle_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(texture_handle_);
        }
        for (BufferHandle handle : data_buffer_handles_) {
            if (handle != INVALID_BUFFER) renderer_->DestroyBuffer(handle);
        }
    }
    depth_pipeline_ = INVALID_PIPELINE;
    depth_shader_ = INVALID_SHADER;
    texture_handle_ = INVALID_TEXTURE;
    data_buffer_handles_.clear();
    current_data_buffer_handle_ = INVALID_BUFFER;
    depth_sampler_.reset();
    depth_texture_.reset();
    rendered_layer_count_ = 0;
    renderer_ = nullptr;
    device_ = nullptr;
}

bool LocalShadowMap::AddShadowView(
    const Mat4& light_view_proj, float far_plane, float bias) {
    if (rendered_layer_count_ >= config_.max_layers ||
        rendered_layer_count_ >= kMaxLocalShadowLayers) {
        return false;
    }
    const uint32_t layer = rendered_layer_count_++;
    gpu_data_.light_view_proj[layer] = light_view_proj;
    gpu_data_.shadow_params[layer] = Vec4(
        config_.near_plane, far_plane, bias, config_.enabled ? 1.0f : 0.0f);
    return true;
}

void LocalShadowMap::Update(
    const RenderFrameData& frame_data, uint32_t frame_index) {
    if (!renderer_ || data_buffer_handles_.empty()) return;
    current_data_buffer_handle_ =
        data_buffer_handles_[frame_index % data_buffer_handles_.size()];

    gpu_data_ = GPUData{};
    rendered_layer_count_ = 0;
    const float near_plane = std::max(0.001f, config_.near_plane);

    constexpr Vec3 point_dirs[6] = {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
    };
    constexpr Vec3 point_ups[6] = {
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
    };

    for (const PointLight& light : frame_data.point_lights) {
        if (!light.casts_shadow) continue;
        const float far_plane = std::max(near_plane + 0.01f, light.range);
        const Mat4 projection = PerspectiveRH_ZO(
            HalfPi<float>(), 1.0f, near_plane, far_plane);
        for (uint32_t face = 0; face < 6; ++face) {
            const Mat4 view = LookAtRH(
                light.position, light.position + point_dirs[face],
                point_ups[face]);
            if (!AddShadowView(
                    projection * view, far_plane,
                    light.shadow_bias > 0.0f ?
                        light.shadow_bias : config_.default_bias)) {
                break;
            }
        }
    }

    for (const SpotLight& light : frame_data.spot_lights) {
        if (!light.casts_shadow) continue;
        const float far_plane = std::max(near_plane + 0.01f, light.range);
        const float fov = std::clamp(
            light.outer_cone_angle * 2.0f,
            Radians(1.0f), Radians(170.0f));
        const Vec3 direction = SafeDirection(
            light.direction, Vec3(0.0f, -1.0f, 0.0f));
        const Mat4 view = LookAtRH(
            light.position, light.position + direction,
            SafeUp(direction, Vec3(0.0f, 1.0f, 0.0f)));
        const Mat4 projection =
            PerspectiveRH_ZO(fov, 1.0f, near_plane, far_plane);
        AddShadowView(
            projection * view, far_plane,
            light.shadow_bias > 0.0f ?
                light.shadow_bias : config_.default_bias);
    }

    for (const AreaLight& light : frame_data.area_lights) {
        if (!light.casts_shadow) continue;
        const float far_plane = std::max(near_plane + 0.01f, light.range);
        const Vec3 direction = SafeDirection(
            light.direction, Vec3(0.0f, -1.0f, 0.0f));
        const Vec3 up = SafeUp(direction, light.up);
        const Mat4 view = LookAtRH(
            light.position, light.position + direction, up);
        const float half_width = std::max(0.1f, light.width * 0.5f);
        const float half_height = light.shape == AreaLightShape::Circle ?
            half_width : std::max(0.1f, light.height * 0.5f);
        const float shadow_half_width =
            half_width + far_plane * 0.5f;
        const float shadow_half_height =
            half_height + far_plane * 0.5f;
        const Mat4 projection = OrthoRH_ZO(
            -shadow_half_width, shadow_half_width,
            -shadow_half_height, shadow_half_height,
            near_plane, far_plane);
        AddShadowView(
            projection * view, far_plane,
            light.shadow_bias > 0.0f ?
                light.shadow_bias : config_.default_bias);
    }

    gpu_data_.options = IVec4(
        static_cast<int32_t>(rendered_layer_count_),
        static_cast<int32_t>(config_.resolution),
        config_.enabled ? 1 : 0, 0);
    renderer_->UpdateBuffer(
        current_data_buffer_handle_, &gpu_data_, sizeof(gpu_data_));
}

bool LocalShadowMap::Render(
    IRHICommandBuffer* command_buffer, const RenderFrameData& frame_data) {
    if (!renderer_ || !depth_texture_ ||
        depth_pipeline_ == INVALID_PIPELINE || !config_.enabled) {
        return false;
    }
    const std::vector<DrawCall> shadow_draws =
        CollectShadowCasters(frame_data, config_.caster_layer_mask);
    for (uint32_t layer = 0; layer < rendered_layer_count_; ++layer) {
        MaterialParameters parameters;
        parameters.SetMatrix4(
            "lightViewProjMatrix", gpu_data_.light_view_proj[layer]);
        if (!renderer_->RenderDepthPass(
                command_buffer, depth_pipeline_, depth_texture_.get(),
                layer, config_.resolution, config_.resolution,
                shadow_draws, parameters)) {
            return false;
        }
    }
    const std::vector<DrawCall> empty_draws;
    for (uint32_t layer = rendered_layer_count_; layer < config_.max_layers;
         ++layer) {
        if (depth_texture_->GetState(layer) == RHITextureState::ShaderRead) {
            continue;
        }
        if (!renderer_->RenderDepthPass(
                command_buffer, depth_pipeline_, depth_texture_.get(),
                layer, config_.resolution, config_.resolution,
                empty_draws, {})) {
            return false;
        }
    }
    return true;
}

bool LocalShadowMap::AddRenderGraphPasses(
    RenderGraph& graph, const RenderFrameData& frame_data) {
    if (!renderer_ || !depth_texture_ ||
        depth_pipeline_ == INVALID_PIPELINE || !config_.enabled) {
        return false;
    }
    auto shadow_draws = std::make_shared<std::vector<DrawCall>>(
        CollectShadowCasters(frame_data, config_.caster_layer_mask));
    for (uint32_t layer = 0; layer < rendered_layer_count_; ++layer) {
        graph.AddPass(
            "Local Shadow Layer " + std::to_string(layer),
            [this](RenderGraphPassBuilder& builder) {
                builder.WriteDepth(
                    texture_handle_,
                    RenderGraphAttachmentOps::ClearDepthStore(1.0f));
            },
            [this, layer, shadow_draws](
                const RenderGraphContext& context) {
                MaterialParameters parameters;
                parameters.SetMatrix4(
                    "lightViewProjMatrix",
                    gpu_data_.light_view_proj[layer]);
                DepthRenderPassDesc desc;
                desc.pipeline = depth_pipeline_;
                desc.depth_texture = depth_texture_.get();
                desc.layer = layer;
                desc.width = config_.resolution;
                desc.height = config_.resolution;
                desc.draws = shadow_draws.get();
                desc.pass_parameters = parameters;
                desc.depth_attachment_ops = context.GetAttachmentOps(
                    RenderGraphResource::Texture(texture_handle_),
                    RenderGraphTextureAccess::DepthAttachment,
                    RenderGraphAttachmentOps::ClearDepthStore(1.0f));
                return renderer_->RenderDepthPass(
                    context.command_buffer, desc);
            });
    }
    auto empty_draws = std::make_shared<std::vector<DrawCall>>();
    for (uint32_t layer = rendered_layer_count_; layer < config_.max_layers;
         ++layer) {
        if (depth_texture_->GetState(layer) == RHITextureState::ShaderRead) {
            continue;
        }
        graph.AddPass(
            "Initialize Local Shadow Layer " + std::to_string(layer),
            [this](RenderGraphPassBuilder& builder) {
                builder.WriteDepth(
                    texture_handle_,
                    RenderGraphAttachmentOps::ClearDepthStore(1.0f));
            },
            [this, layer, empty_draws](
                const RenderGraphContext& context) {
                DepthRenderPassDesc desc;
                desc.pipeline = depth_pipeline_;
                desc.depth_texture = depth_texture_.get();
                desc.layer = layer;
                desc.width = config_.resolution;
                desc.height = config_.resolution;
                desc.draws = empty_draws.get();
                desc.depth_attachment_ops = context.GetAttachmentOps(
                    RenderGraphResource::Texture(texture_handle_),
                    RenderGraphTextureAccess::DepthAttachment,
                    RenderGraphAttachmentOps::ClearDepthStore(1.0f));
                return renderer_->RenderDepthPass(
                    context.command_buffer, desc);
            });
    }
    return true;
}

void LocalShadowMap::ApplyToMaterial(Material* material) const {
    if (!material) return;
    ApplyToMaterial(&material->GetParameters());
}

void LocalShadowMap::ApplyToMaterial(MaterialParameters* material) const {
    if (!material) return;
    material->SetTexture("gLocalShadowMap", texture_handle_);
    material->SetBuffer("gLocalShadowData", current_data_buffer_handle_);
}

}  // namespace leisure
