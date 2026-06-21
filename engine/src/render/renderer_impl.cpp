#include "leisure/render/renderer_impl.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <cstring>
#include <glm/glm.hpp>

namespace leisure {
    Renderer::Renderer() {
        SPDLOG_INFO("Renderer constructed");
    }

    Renderer::~Renderer() {
        SPDLOG_INFO("Renderer destroyed");
    }

    bool Renderer::Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
        if (!device || !swapchain) {
            SPDLOG_ERROR("Invalid device or swapchain for renderer initialization");
            return false;
        }

        device_ = device;
        swapchain_ = swapchain;

        // Create descriptor pool via RHI abstraction
        descriptor_pool_ = CreateRHIDescriptorPool(
            device_,
            256,
            {RHIDescriptorType::CombinedImageSampler}
        );
        if (!descriptor_pool_) {
            SPDLOG_ERROR("Failed to create descriptor pool");
            return false;
        }

        // Create descriptor set layout for combined image sampler (single texture)
        std::vector<RHIDescriptorSetLayoutBinding> bindings = {{
            .binding = 0,
            .descriptor_type = RHIDescriptorType::CombinedImageSampler,
            .descriptor_count = 1,
            .stage_flags = 0
        }};
        descriptor_set_layout_ = CreateRHIDescriptorSetLayout(device_, bindings);
        if (!descriptor_set_layout_) {
            SPDLOG_ERROR("Failed to create descriptor set layout");
            return false;
        }

        // Create PBR descriptor set layout (8 combined image sampler bindings)
        // [0]=albedo, [1]=normal, [2]=metallicRoughness, [3]=occlusion, [4]=emissive
        // [5]=irradiance, [6]=prefiltered, [7]=brdfLUT
        std::vector<RHIDescriptorSetLayoutBinding> pbr_bindings;
        for (uint32_t i = 0; i < 8; ++i) {
            pbr_bindings.push_back({
                .binding = i,
                .descriptor_type = RHIDescriptorType::CombinedImageSampler,
                .descriptor_count = 1,
                .stage_flags = 0
            });
        }
        pbr_descriptor_set_layout_ = CreateRHIDescriptorSetLayout(device_, pbr_bindings);
        if (!pbr_descriptor_set_layout_) {
            SPDLOG_ERROR("Failed to create PBR descriptor set layout");
            return false;
        }

        // Initialize default vertex layout
        CreateDefaultVertexLayout(default_vertex_binding_, default_vertex_attributes_);
        default_layout_initialized_ = true;

        SPDLOG_INFO("Renderer initialized successfully");
        return true;
    }

    void Renderer::Cleanup() {
        descriptor_pool_.reset();
        descriptor_set_layout_.reset();
        pbr_descriptor_set_layout_.reset();

        for (auto& [handle, resource] : pipelines_) {
            resource.pipeline.reset();
        }
        pipelines_.clear();

        for (auto& [handle, resource] : meshes_) {
            resource.vertex_buffer.reset();
            resource.index_buffer.reset();
        }
        meshes_.clear();

        for (auto& [handle, resource] : shaders_) {
            resource.shader.reset();
        }
        shaders_.clear();

        textures_.clear();
        pending_draws_.clear();
        frame_descriptor_sets_.clear();

        device_ = nullptr;
        swapchain_ = nullptr;
        default_layout_initialized_ = false;

        SPDLOG_DEBUG("Renderer resources cleaned up");
    }

    void Renderer::ResetDescriptorPool(uint32_t frame_index) {
        // Free all descriptor sets that were allocated for the given frame slot.
        // By the time this is called (after fence wait), the GPU has finished
        // executing the command buffer that used these sets.
        if (frame_index < frame_descriptor_sets_.size()) {
            if (descriptor_pool_) {
                for (void* ds : frame_descriptor_sets_[frame_index]) {
                    descriptor_pool_->FreeDescriptorSet(ds);
                }
            }
            frame_descriptor_sets_[frame_index].clear();
        }
    }

    void Renderer::WaitIdle() {
        if (device_) {
            device_->WaitIdle();
        }
    }

    ShaderHandle Renderer::LoadShader(const std::string& file_path, const std::string& entry_point) {
        if (!device_) {
            SPDLOG_ERROR("Renderer not initialized");
            return INVALID_SHADER;
        }

        std::string spv_path = file_path;
        size_t ext_pos = spv_path.find_last_of('.');
        if (ext_pos != std::string::npos) {
            spv_path.replace(ext_pos, std::string::npos, ".spv");
        } else {
            spv_path += ".spv";
        }

        RHIShaderStage stage = RHIShaderStage::Vertex;
        if (entry_point == "fragMain" || file_path.find("frag") != std::string::npos) {
            stage = RHIShaderStage::Fragment;
        }

        auto shader = CreateRHIShader(device_, spv_path, stage);
        if (!shader) {
            SPDLOG_ERROR("Failed to load shader: {}", spv_path);
            return INVALID_SHADER;
        }

        ShaderHandle handle = next_shader_id_++;
        shaders_[handle] = ShaderResource{
            .shader = std::move(shader),
            .source_path = file_path,
            .entry_point = entry_point
        };

        SPDLOG_DEBUG("Shader loaded: {} (handle={})", file_path, handle);
        return handle;
    }

    void Renderer::DestroyShader(ShaderHandle shader) {
        auto it = shaders_.find(shader);
        if (it != shaders_.end()) {
            it->second.shader.reset();
            shaders_.erase(it);
            SPDLOG_DEBUG("Shader destroyed: handle={}", shader);
        }
    }

    MeshHandle Renderer::CreateMesh(const MeshData& mesh_data) {
        if (!device_ || mesh_data.vertices.empty()) {
            return INVALID_MESH;
        }

        size_t vertex_buffer_size = sizeof(Vertex) * mesh_data.vertices.size();
        auto vertex_buffer = CreateRHIBuffer(
            device_,
            vertex_buffer_size,
            RHIBufferUsage::Vertex,
            mesh_data.vertices.data()
        );

        if (!vertex_buffer) {
            SPDLOG_ERROR("Failed to create vertex buffer");
            return INVALID_MESH;
        }

        std::unique_ptr<IRHIBuffer> index_buffer;
        uint32_t index_count = 0;

        if (!mesh_data.indices.empty()) {
            size_t index_buffer_size = sizeof(uint32_t) * mesh_data.indices.size();
            index_buffer = CreateRHIBuffer(
                device_,
                index_buffer_size,
                RHIBufferUsage::Index,
                mesh_data.indices.data()
            );

            if (index_buffer) {
                index_count = static_cast<uint32_t>(mesh_data.indices.size());
            }
        }

        MeshHandle handle = next_mesh_id_++;
        meshes_[handle] = MeshResource{
            .vertex_buffer = std::move(vertex_buffer),
            .index_buffer = std::move(index_buffer),
            .vertex_count = static_cast<uint32_t>(mesh_data.vertices.size()),
            .index_count = index_count
        };

        SPDLOG_DEBUG("Mesh created: {} vertices, {} indices (handle={})",
                     mesh_data.vertices.size(), index_count, handle);
        return handle;
    }

    void Renderer::DestroyMesh(MeshHandle mesh) {
        auto it = meshes_.find(mesh);
        if (it != meshes_.end()) {
            it->second.vertex_buffer.reset();
            it->second.index_buffer.reset();
            meshes_.erase(it);
            SPDLOG_DEBUG("Mesh destroyed: handle={}", mesh);
        }
    }

    PipelineHandle Renderer::CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) {
        if (!device_) {
            return INVALID_PIPELINE;
        }

        auto vs_it = shaders_.find(vertex_shader);
        auto fs_it = shaders_.find(fragment_shader);

        if (vs_it == shaders_.end() || fs_it == shaders_.end()) {
            SPDLOG_ERROR("Invalid shader handles for pipeline creation");
            return INVALID_PIPELINE;
        }

        if (!vs_it->second.shader || !fs_it->second.shader) {
            SPDLOG_ERROR("Invalid shaders for pipeline creation");
            return INVALID_PIPELINE;
        }

        RHIPipelineDesc desc;
        desc.vertex_shader = vs_it->second.shader.get();
        desc.fragment_shader = fs_it->second.shader.get();

        desc.vertex_bindings.push_back(default_vertex_binding_);
        desc.vertex_attributes = default_vertex_attributes_;

        desc.topology = Topology::TriangleList;
        desc.polygon_mode = PolygonMode::Fill;
        desc.cull_mode = CullMode::Back;
        desc.front_face = FrontFace::CounterClockwise;
        desc.color_write_mask = ColorComponent::RGBA;
        desc.dynamic_states = DynamicState::Viewport | DynamicState::Scissor;
        desc.push_constant_size = 208;
        desc.color_attachment_format = Format::B8G8R8A8_SRGB;

        // Single texture descriptor set layout
        desc.descriptor_bindings.push_back({
            .binding = 0,
            .descriptor_type = RHIDescriptorType::CombinedImageSampler,
            .descriptor_count = 1,
            .stage_flags = 0
        });

        auto pipeline = CreateRHIPipeline(device_, desc);
        if (!pipeline) {
            SPDLOG_ERROR("Failed to create graphics pipeline");
            return INVALID_PIPELINE;
        }

        PipelineHandle handle = next_pipeline_id_++;
        pipelines_[handle] = PipelineResource{
            .pipeline = std::move(pipeline),
            .vertex_shader = vertex_shader,
            .fragment_shader = fragment_shader,
            .is_pbr = false
        };

        SPDLOG_DEBUG("Pipeline created (handle={})", handle);
        return handle;
    }

    PipelineHandle Renderer::CreatePBRPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) {
        if (!device_) {
            return INVALID_PIPELINE;
        }

        auto vs_it = shaders_.find(vertex_shader);
        auto fs_it = shaders_.find(fragment_shader);

        if (vs_it == shaders_.end() || fs_it == shaders_.end()) {
            SPDLOG_ERROR("Invalid shader handles for PBR pipeline creation");
            return INVALID_PIPELINE;
        }

        if (!vs_it->second.shader || !fs_it->second.shader) {
            SPDLOG_ERROR("Invalid shaders for PBR pipeline creation");
            return INVALID_PIPELINE;
        }

        RHIPipelineDesc desc;
        desc.vertex_shader = vs_it->second.shader.get();
        desc.fragment_shader = fs_it->second.shader.get();

        desc.vertex_bindings.push_back(default_vertex_binding_);
        desc.vertex_attributes = default_vertex_attributes_;

        desc.topology = Topology::TriangleList;
        desc.polygon_mode = PolygonMode::Fill;
        desc.cull_mode = CullMode::Back;
        desc.front_face = FrontFace::CounterClockwise;
        desc.color_write_mask = ColorComponent::RGBA;
        desc.dynamic_states = DynamicState::Viewport | DynamicState::Scissor;
        desc.push_constant_size = 272;  // PBR: VS(128) + FS(256), SPIR-V merged = 264, round up
        desc.color_attachment_format = Format::B8G8R8A8_SRGB;

        // PBR uses 8 texture bindings
        // [0]=albedo, [1]=normal, [2]=metallicRoughness, [3]=occlusion, [4]=emissive
        // [5]=irradiance, [6]=prefiltered, [7]=brdfLUT
        for (uint32_t i = 0; i < 8; ++i) {
            desc.descriptor_bindings.push_back({
                .binding = i,
                .descriptor_type = RHIDescriptorType::CombinedImageSampler,
                .descriptor_count = 1,
                .stage_flags = 0
            });
        }

        auto pipeline = CreateRHIPipeline(device_, desc);
        if (!pipeline) {
            SPDLOG_ERROR("Failed to create PBR pipeline");
            return INVALID_PIPELINE;
        }

        PipelineHandle handle = next_pipeline_id_++;
        pipelines_[handle] = PipelineResource{
            .pipeline = std::move(pipeline),
            .vertex_shader = vertex_shader,
            .fragment_shader = fragment_shader,
            .is_pbr = true
        };

        SPDLOG_DEBUG("PBR pipeline created (handle={})", handle);
        return handle;
    }

    void Renderer::DestroyPipeline(PipelineHandle pipeline) {
        auto it = pipelines_.find(pipeline);
        if (it != pipelines_.end()) {
            it->second.pipeline.reset();
            pipelines_.erase(it);
            SPDLOG_DEBUG("Pipeline destroyed: handle={}", pipeline);
        }
    }

    TextureHandle Renderer::RegisterTexture(IRHITexture* texture, IRHISampler* sampler) {
        if (!texture || !sampler) {
            SPDLOG_ERROR("Invalid texture or sampler for registration");
            return INVALID_TEXTURE;
        }

        TextureHandle handle = next_texture_id_++;
        textures_[handle] = TextureResource{
            .rhi_texture = texture,
            .rhi_sampler = sampler
        };

        SPDLOG_DEBUG("Texture registered (handle={})", handle);
        return handle;
    }

    void Renderer::DestroyTexture(TextureHandle texture) {
        auto it = textures_.find(texture);
        if (it != textures_.end()) {
            textures_.erase(it);
            SPDLOG_DEBUG("Texture destroyed: handle={}", texture);
        }
    }

    void* Renderer::CreateDescriptorSetForTexture(IRHITexture* texture, IRHISampler* sampler, void* descriptor_set_layout) {
        if (!descriptor_pool_ || !texture || !sampler || !descriptor_set_layout) {
            return nullptr;
        }

        void* descriptor_set = descriptor_pool_->AllocateDescriptorSet(descriptor_set_layout_.get());
        if (!descriptor_set) {
            SPDLOG_ERROR("Failed to allocate descriptor set");
            return nullptr;
        }

        descriptor_pool_->WriteImageSampler(descriptor_set, 0, texture, sampler);
        return descriptor_set;
    }

    void Renderer::BindPBRTextures(IRHICommandBuffer* command_buffer, const DrawCall& draw_call,
                                    const PipelineResource& pipeline_resource) {
        void* pipeline_layout = pipeline_resource.pipeline->GetNativePipelineLayout();
        void* desc_set_layout = pipeline_resource.pipeline->GetNativeDescriptorSetLayout();
        if (!pipeline_layout || !desc_set_layout) return;

        // Allocate a descriptor set using the pipeline's own descriptor set layout.
        // IMPORTANT: must use the same layout that was used to create the pipeline layout,
        // otherwise the descriptor set will be incompatible.
        void* descriptor_set = descriptor_pool_->AllocateDescriptorSetWithRawLayout(desc_set_layout);
        if (!descriptor_set) {
            SPDLOG_WARN("Failed to allocate PBR descriptor set");
            return;
        }

        // Track this set for later freeing (indexed by current frame slot)
        frame_descriptor_sets_[current_frame_slot_].push_back(descriptor_set);

        // Texture bindings:
        // [0]=albedo, [1]=normal, [2]=metallicRoughness, [3]=occlusion, [4]=emissive
        // [5]=irradiance, [6]=prefiltered, [7]=brdfLUT
        struct TextureSlot {
            TextureHandle handle;
            uint32_t binding;
        };

        TextureSlot slots[] = {
            {draw_call.pbr_material.albedo_texture, 0},
            {draw_call.pbr_material.normal_texture, 1},
            {draw_call.pbr_material.metallic_roughness_texture, 2},
            {draw_call.pbr_material.occlusion_texture, 3},
            {draw_call.pbr_material.emissive_texture, 4},
            {draw_call.ibl_irradiance, 5},
            {draw_call.ibl_prefiltered, 6},
            {draw_call.ibl_brdf_lut, 7},
        };

        bool any_bound = false;
        for (const auto& slot : slots) {
            if (slot.handle == INVALID_TEXTURE) continue;

            auto tex_it = textures_.find(slot.handle);
            if (tex_it == textures_.end()) continue;
            if (!tex_it->second.rhi_texture || !tex_it->second.rhi_sampler) continue;

            // Write this texture to the descriptor set at the correct binding
            descriptor_pool_->WriteImageSampler(descriptor_set, slot.binding,
                                                tex_it->second.rhi_texture,
                                                tex_it->second.rhi_sampler);
            any_bound = true;
        }

        if (any_bound) {
            command_buffer->BindDescriptorSet(pipeline_layout, descriptor_set);
        }
    }

    void Renderer::SubmitDraw(const DrawCall& draw_call) {
        pending_draws_.push_back(draw_call);
    }

    bool Renderer::RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index, uint32_t frame_index) {
        if (!command_buffer || !swapchain_) {
            SPDLOG_ERROR("Invalid command buffer or swapchain");
            return false;
        }

        // Store the frame slot so BindPBRTextures knows where to record descriptor sets
        current_frame_slot_ = frame_index;

        // Ensure per-frame descriptor set tracking is sized correctly
        if (frame_index >= frame_descriptor_sets_.size()) {
            frame_descriptor_sets_.resize(frame_index + 1);
        }

        void* image = swapchain_->GetNativeImage(image_index);
        void* image_view = swapchain_->GetNativeImageView(image_index);

        if (!image || !image_view) {
            SPDLOG_ERROR("Invalid swapchain image or view at index {}", image_index);
            return false;
        }

        uint32_t width = swapchain_->GetWidth();
        uint32_t height = swapchain_->GetHeight();

        float clear_color[4] = {0.1f, 0.1f, 0.2f, 1.0f};

        command_buffer->BeginRendering(image_view, image, width, height, clear_color);

        for (const auto& draw_call : pending_draws_) {
            ExecuteDrawCall(command_buffer, draw_call);
        }

        command_buffer->EndRendering(image);

        pending_draws_.clear();

        return true;
    }

    void Renderer::FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        // Legacy compatibility: use frame slot 0
        RenderFrame(command_buffer, image_index, 0);
    }

    void Renderer::ExecuteDrawCall(IRHICommandBuffer* command_buffer, const DrawCall& draw_call) {
        auto pipeline_it = pipelines_.find(draw_call.pipeline);
        auto mesh_it = meshes_.find(draw_call.mesh);

        if (pipeline_it == pipelines_.end() || mesh_it == meshes_.end()) {
            SPDLOG_WARN("Invalid pipeline or mesh in draw call");
            return;
        }

        const auto& pipeline_resource = pipeline_it->second;
        const auto& mesh_resource = mesh_it->second;

        if (!pipeline_resource.pipeline || !pipeline_resource.pipeline->GetNativeHandle()) {
            SPDLOG_ERROR("Pipeline has invalid native handle");
            return;
        }

        uint32_t width = swapchain_->GetWidth();
        uint32_t height = swapchain_->GetHeight();

        command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f);
        command_buffer->SetScissor(0, 0, width, height);
        command_buffer->BindPipeline(pipeline_resource.pipeline->GetNativeHandle());

        // Bind texture(s)
        if (pipeline_resource.is_pbr) {
            BindPBRTextures(command_buffer, draw_call, pipeline_resource);
        } else if (draw_call.texture != INVALID_TEXTURE) {
            auto tex_it = textures_.find(draw_call.texture);
            if (tex_it != textures_.end() && tex_it->second.rhi_texture && tex_it->second.rhi_sampler) {
                void* desc_layout = pipeline_resource.pipeline->GetNativeDescriptorSetLayout();
                void* pipeline_layout = pipeline_resource.pipeline->GetNativePipelineLayout();
                if (desc_layout && pipeline_layout) {
                    auto& desc_sets = tex_it->second.descriptor_sets;
                    auto cache_it = desc_sets.find(desc_layout);
                    void* descriptor_set = nullptr;

                    if (cache_it != desc_sets.end()) {
                        descriptor_set = cache_it->second;
                    } else {
                        descriptor_set = CreateDescriptorSetForTexture(
                            tex_it->second.rhi_texture,
                            tex_it->second.rhi_sampler,
                            desc_layout
                        );
                        if (descriptor_set) {
                            desc_sets[desc_layout] = descriptor_set;
                        }
                    }

                    if (descriptor_set) {
                        command_buffer->BindDescriptorSet(pipeline_layout, descriptor_set);
                    }
                }
            }
        }

        command_buffer->BindVertexBuffer(0, mesh_resource.vertex_buffer.get(), 0);

        void* pipeline_layout = pipeline_resource.pipeline->GetNativePipelineLayout();

        // Push model matrix (64 bytes at offset 0)
        const glm::mat4& world_matrix = draw_call.transform.GetWorldMatrix();
        command_buffer->PushConstants(
            pipeline_layout,
            0x1 | 0x2,
            0,
            sizeof(glm::mat4),
            &world_matrix
        );

        // Push view-projection matrix (64 bytes at offset 64)
        command_buffer->PushConstants(
            pipeline_layout,
            0x1 | 0x2,
            sizeof(glm::mat4),
            sizeof(glm::mat4),
            &draw_call.frame.view_proj
        );

        if (pipeline_resource.is_pbr) {
            // Push PBR lighting params (64 bytes at offset 128)
            command_buffer->PushConstants(
                pipeline_layout,
                0x1 | 0x2,
                2 * sizeof(glm::mat4),
                sizeof(PBRLightingParams),
                &draw_call.pbr_lighting
            );

            // Push PBR material params (72 bytes at offset 192, shader-side only)
            // NOTE: PBRMaterialParams contains extra TextureHandle fields that are NOT
            // in the shader push constant block. We only push the shader-relevant portion.
            command_buffer->PushConstants(
                pipeline_layout,
                0x1 | 0x2,
                2 * sizeof(glm::mat4) + sizeof(PBRLightingParams),
                sizeof(PBRMaterialParams) - 5 * sizeof(TextureHandle),
                &draw_call.pbr_material
            );
        } else {
            // Push Blinn-Phong lighting params (80 bytes at offset 128)
            command_buffer->PushConstants(
                pipeline_layout,
                0x1 | 0x2,
                2 * sizeof(glm::mat4),
                sizeof(LightingParams),
                &draw_call.lighting
            );
        }

        if (mesh_resource.index_count > 0 && mesh_resource.index_buffer) {
            command_buffer->BindIndexBuffer(mesh_resource.index_buffer.get(), 0);
            command_buffer->DrawIndexed(mesh_resource.index_count, 1, 0, 0, 0);
        } else {
            command_buffer->Draw(mesh_resource.vertex_count, 1, 0, 0);
        }
    }

    void Renderer::CreateDefaultVertexLayout(RHIVertexBinding& binding, std::vector<RHIVertexAttribute>& attributes) {
        binding.binding = 0;
        binding.stride = sizeof(Vertex);
        binding.input_rate = InputRate::Vertex;

        attributes.push_back({
            .location = 0,
            .binding = 0,
            .offset = offsetof(Vertex, position),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 1,
            .binding = 0,
            .offset = offsetof(Vertex, color),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 2,
            .binding = 0,
            .offset = offsetof(Vertex, texcoord),
            .format = Format::R32G32_SFLOAT
        });

        attributes.push_back({
            .location = 3,
            .binding = 0,
            .offset = offsetof(Vertex, normal),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 4,
            .binding = 0,
            .offset = offsetof(Vertex, tangent),
            .format = Format::R32G32B32A32_SFLOAT
        });
    }
}
