#include "leisure/render/renderer_impl.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <glm/glm.hpp>
#include <regex>
#include <unordered_set>

namespace leisure {
    namespace {
        uint32_t ShaderPropertyTypeSize(ShaderPropertyType type) {
            switch (type) {
                case ShaderPropertyType::Float:
                case ShaderPropertyType::Int:
                    return 4;
                case ShaderPropertyType::Vector2:
                    return 8;
                case ShaderPropertyType::Vector3:
                    return 12;
                case ShaderPropertyType::Vector4:
                    return 16;
                case ShaderPropertyType::Matrix4:
                    return 64;
                default:
                    return 0;
            }
        }

        ShaderPropertyType ParseShaderPropertyType(const std::string& type_name) {
            if (type_name == "float") return ShaderPropertyType::Float;
            if (type_name == "int") return ShaderPropertyType::Int;
            if (type_name == "float2") return ShaderPropertyType::Vector2;
            if (type_name == "float3") return ShaderPropertyType::Vector3;
            if (type_name == "float4") return ShaderPropertyType::Vector4;
            if (type_name == "float4x4") return ShaderPropertyType::Matrix4;
            return ShaderPropertyType::Unknown;
        }

        void CopyBytes(std::vector<uint8_t>& data, uint32_t offset, uint32_t size, const void* source) {
            if (offset + size > data.size() || !source) return;
            std::memcpy(data.data() + offset, source, size);
        }

        const ShaderProperty* FindProperty(const ShaderLayout& layout, const std::string& name) {
            for (const auto& property : layout.push_constant_properties) {
                if (property.name == name) return &property;
            }
            return nullptr;
        }

    }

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

        // Initialize default vertex layout
        CreateDefaultVertexLayout(default_vertex_binding_, default_vertex_attributes_);
        default_layout_initialized_ = true;

        SPDLOG_INFO("Renderer initialized successfully");
        return true;
    }

    void Renderer::Cleanup() {
        descriptor_pool_.reset();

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
            .entry_point = entry_point,
            .layout = ReflectShaderLayout(file_path)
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
        ShaderLayout pipeline_layout = MergeShaderLayouts(vs_it->second.layout, fs_it->second.layout);
        desc.push_constant_size = pipeline_layout.push_constant_size > 0 ? pipeline_layout.push_constant_size : 208;
        desc.color_attachment_format = Format::B8G8R8A8_SRGB;

        for (const auto& texture_binding : pipeline_layout.texture_bindings) {
            desc.descriptor_bindings.push_back({
                .binding = texture_binding.binding,
                .descriptor_type = RHIDescriptorType::CombinedImageSampler,
                .descriptor_count = 1,
                .stage_flags = 0
            });
        }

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
            .layout = std::move(pipeline_layout)
        };

        SPDLOG_DEBUG("Pipeline created (handle={})", handle);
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

    void Renderer::BindMaterialTextures(IRHICommandBuffer* command_buffer, const DrawCall& draw_call,
                                        const PipelineResource& pipeline_resource) {
        void* pipeline_layout = pipeline_resource.pipeline->GetNativePipelineLayout();
        void* desc_set_layout = pipeline_resource.pipeline->GetNativeDescriptorSetLayout();
        if (!pipeline_layout || !desc_set_layout || pipeline_resource.layout.texture_bindings.empty()) return;

        void* descriptor_set = descriptor_pool_->AllocateDescriptorSetWithRawLayout(desc_set_layout);
        if (!descriptor_set) {
            SPDLOG_WARN("Failed to allocate material descriptor set");
            return;
        }
        frame_descriptor_sets_[current_frame_slot_].push_back(descriptor_set);

        bool any_bound = false;
        for (const auto& binding : pipeline_resource.layout.texture_bindings) {
            TextureHandle texture_handle = draw_call.material.GetTexture(binding.name);
            if (texture_handle == INVALID_TEXTURE) continue;

            auto tex_it = textures_.find(texture_handle);
            if (tex_it == textures_.end()) continue;
            if (!tex_it->second.rhi_texture || !tex_it->second.rhi_sampler) continue;

            descriptor_pool_->WriteImageSampler(descriptor_set, binding.binding,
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

        // Store the frame slot so transient descriptor sets can be freed safely.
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

        BindMaterialTextures(command_buffer, draw_call, pipeline_resource);

        command_buffer->BindVertexBuffer(0, mesh_resource.vertex_buffer.get(), 0);

        void* pipeline_layout = pipeline_resource.pipeline->GetNativePipelineLayout();

        if (pipeline_resource.layout.push_constant_size > 0) {
            std::vector<uint8_t> push_data(pipeline_resource.layout.push_constant_size, 0);
            FillBuiltinPushConstants(push_data, pipeline_resource.layout, draw_call);
            ApplyMaterialPushConstants(push_data, pipeline_resource.layout, draw_call.material);

            command_buffer->PushConstants(
                pipeline_layout,
                0x1 | 0x2,
                0,
                static_cast<uint32_t>(push_data.size()),
                push_data.data()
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

    ShaderLayout Renderer::ReflectShaderLayout(const std::string& file_path) {
        ShaderLayout layout;

        std::ifstream file(file_path);
        if (!file) {
            SPDLOG_WARN("Unable to read shader source for reflection: {}", file_path);
            return layout;
        }

        std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        std::regex texture_regex(
            R"(\[\[vk::binding\((\d+)\s*,\s*(\d+)\)\]\]\s*(Texture\w*)\s+([A-Za-z_][A-Za-z0-9_]*))");
        for (auto it = std::sregex_iterator(source.begin(), source.end(), texture_regex);
             it != std::sregex_iterator(); ++it) {
            ShaderTextureBinding binding;
            binding.binding = static_cast<uint32_t>(std::stoul((*it)[1].str()));
            binding.set = static_cast<uint32_t>(std::stoul((*it)[2].str()));
            binding.name = (*it)[4].str();
            layout.texture_bindings.push_back(binding);
        }

        size_t push_attr_pos = source.find("[[vk::push_constant]]");
        if (push_attr_pos == std::string::npos) {
            return layout;
        }

        size_t brace_begin = source.find('{', push_attr_pos);
        size_t brace_end = source.find("};", brace_begin);
        if (brace_begin == std::string::npos || brace_end == std::string::npos || brace_end <= brace_begin) {
            SPDLOG_WARN("Failed to parse push constant cbuffer in shader: {}", file_path);
            return layout;
        }

        std::string body = source.substr(brace_begin + 1, brace_end - brace_begin - 1);
        std::regex field_regex(R"(\b(float4x4|float4|float3|float2|float|int)\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");

        uint32_t offset = 0;
        for (auto it = std::sregex_iterator(body.begin(), body.end(), field_regex);
             it != std::sregex_iterator(); ++it) {
            ShaderProperty property;
            property.type = ParseShaderPropertyType((*it)[1].str());
            property.name = (*it)[2].str();
            property.offset = offset;
            property.size = ShaderPropertyTypeSize(property.type);
            if (property.size == 0) continue;

            layout.push_constant_properties.push_back(property);
            offset += property.size;
        }
        layout.push_constant_size = (offset + 15u) & ~15u;

        SPDLOG_DEBUG("Shader reflected: {} (push={} bytes, textures={})",
                     file_path, layout.push_constant_size, layout.texture_bindings.size());
        return layout;
    }

    ShaderLayout Renderer::MergeShaderLayouts(const ShaderLayout& vertex_layout, const ShaderLayout& fragment_layout) {
        ShaderLayout merged;
        merged.push_constant_properties = vertex_layout.push_constant_properties;
        merged.push_constant_size = vertex_layout.push_constant_size;

        std::unordered_set<std::string> property_names;
        for (const auto& property : merged.push_constant_properties) {
            property_names.insert(property.name);
        }
        for (const auto& property : fragment_layout.push_constant_properties) {
            if (property_names.insert(property.name).second) {
                merged.push_constant_properties.push_back(property);
            }
            merged.push_constant_size = std::max(merged.push_constant_size, property.offset + property.size);
        }
        merged.push_constant_size = std::max(merged.push_constant_size, fragment_layout.push_constant_size);

        merged.texture_bindings = vertex_layout.texture_bindings;
        std::unordered_set<uint32_t> binding_keys;
        for (const auto& binding : merged.texture_bindings) {
            binding_keys.insert((binding.set << 16) | binding.binding);
        }
        for (const auto& binding : fragment_layout.texture_bindings) {
            uint32_t key = (binding.set << 16) | binding.binding;
            if (binding_keys.insert(key).second) {
                merged.texture_bindings.push_back(binding);
            }
        }

        return merged;
    }

    void Renderer::FillBuiltinPushConstants(std::vector<uint8_t>& push_data, const ShaderLayout& layout,
                                            const DrawCall& draw_call) const {
        const glm::mat4& world_matrix = draw_call.transform.GetWorldMatrix();
        if (const auto* property = FindProperty(layout, "modelMatrix")) {
            CopyBytes(push_data, property->offset, property->size, &world_matrix);
        }
        if (const auto* property = FindProperty(layout, "viewProjMatrix")) {
            CopyBytes(push_data, property->offset, property->size, &draw_call.frame.view_proj);
        }
    }

    void Renderer::ApplyMaterialPushConstants(std::vector<uint8_t>& push_data, const ShaderLayout& layout,
                                              const MaterialParameters& material) const {
        for (const auto& property : layout.push_constant_properties) {
            const MaterialValue* value = material.GetValue(property.name);
            if (!value) continue;

            uint32_t copy_size = std::min<uint32_t>(
                property.size, static_cast<uint32_t>(value->data.size()));
            if (copy_size == 0) continue;
            CopyBytes(push_data, property.offset, copy_size, value->data.data());
        }
    }
}
