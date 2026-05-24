#include "leisure/render/renderer_impl.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <cstring>

namespace leisure {
    Renderer::Renderer() {
        SPDLOG_INFO("Renderer constructed");
    }

    Renderer::~Renderer() {
        Cleanup();
        SPDLOG_INFO("Renderer destroyed");
    }

    bool Renderer::Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
        if (!device || !swapchain) {
            SPDLOG_ERROR("Invalid device or swapchain for renderer initialization");
            return false;
        }

        device_ = device;
        swapchain_ = swapchain;

        // Initialize default vertex layout
        CreateDefaultVertexLayout(default_vertex_binding_, default_vertex_attributes_);
        default_layout_initialized_ = true;

        SPDLOG_INFO("Renderer initialized successfully");
        return true;
    }

    void Renderer::Cleanup() {
        // Destroy all pipelines
        for (auto& [handle, resource] : pipelines_) {
            resource.pipeline.reset();
        }
        pipelines_.clear();

        // Destroy all meshes
        for (auto& [handle, resource] : meshes_) {
            resource.vertex_buffer.reset();
            resource.index_buffer.reset();
        }
        meshes_.clear();

        // Destroy all shaders
        for (auto& [handle, resource] : shaders_) {
            resource.shader.reset();
        }
        shaders_.clear();

        // Clear pending draws
        pending_draws_.clear();

        // Reset state
        device_ = nullptr;
        swapchain_ = nullptr;
        default_layout_initialized_ = false;

        SPDLOG_DEBUG("Renderer resources cleaned up");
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

        // Compile shader to SPIRV using external tool (slangc)
        // For now, assume the .spv file already exists
        std::string spv_path = file_path;
        // Replace extension with .spv if needed
        size_t ext_pos = spv_path.find_last_of('.');
        if (ext_pos != std::string::npos) {
            spv_path.replace(ext_pos, std::string::npos, ".spv");
        } else {
            spv_path += ".spv";
        }

        // Determine shader stage from entry point or file path
        RHIShaderStage stage = RHIShaderStage::Vertex;
        if (entry_point == "fragMain" || file_path.find("frag") != std::string::npos) {
            stage = RHIShaderStage::Fragment;
        }

        // Create RHI shader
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

        // Create vertex buffer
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

        // Create index buffer (optional)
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

        // Validate shaders
        if (!vs_it->second.shader || !fs_it->second.shader) {
            SPDLOG_ERROR("Invalid shaders for pipeline creation");
            return INVALID_PIPELINE;
        }

        // Create pipeline description
        RHIPipelineDesc desc;

        // Set shaders
        desc.vertex_shader = vs_it->second.shader.get();
        desc.fragment_shader = fs_it->second.shader.get();

        // Set default vertex layout
        desc.vertex_bindings.push_back(default_vertex_binding_);
        desc.vertex_attributes = default_vertex_attributes_;

        // Set pipeline state
        desc.topology = Topology::TriangleList;
        desc.polygon_mode = PolygonMode::Fill;
        desc.cull_mode = CullMode::Back;
        desc.front_face = FrontFace::CounterClockwise;
        desc.color_write_mask = ColorComponent::RGBA;
        desc.dynamic_states = DynamicState::Viewport | DynamicState::Scissor;
        desc.push_constant_size = sizeof(glm::mat4);  // MVP matrix

        // Get color attachment format from swapchain
        desc.color_attachment_format = Format::B8G8R8A8_SRGB;

        // Create RHI pipeline
        auto pipeline = CreateRHIPipeline(device_, desc);
        if (!pipeline) {
            SPDLOG_ERROR("Failed to create graphics pipeline");
            return INVALID_PIPELINE;
        }

        PipelineHandle handle = next_pipeline_id_++;
        pipelines_[handle] = PipelineResource{
            .pipeline = std::move(pipeline),
            .vertex_shader = vertex_shader,
            .fragment_shader = fragment_shader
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

    void Renderer::SubmitDraw(const DrawCall& draw_call) {
        pending_draws_.push_back(draw_call);
    }

    bool Renderer::RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        if (!command_buffer || !swapchain_) {
            SPDLOG_ERROR("Invalid command buffer or swapchain");
            return false;
        }

        // Get the current swapchain image and view for rendering
        void* image = swapchain_->GetNativeImage(image_index);
        void* image_view = swapchain_->GetNativeImageView(image_index);
        
        // SPDLOG_DEBUG("RenderFrame: image_index={}, image={}, image_view={}", 
        //              image_index, image ? "valid" : "NULL", image_view ? "valid" : "NULL");
        
        if (!image || !image_view) {
            SPDLOG_ERROR("Invalid swapchain image or view at index {}", image_index);
            return false;
        }
        
        uint32_t width = swapchain_->GetWidth();
        uint32_t height = swapchain_->GetHeight();

        // Clear color (dark blue background)
        float clear_color[4] = {0.1f, 0.1f, 0.2f, 1.0f};

        // Begin dynamic rendering pass (with layout transition)
        command_buffer->BeginRendering(image_view, image, width, height, clear_color);

        // Process all pending draw calls (inside the render pass)
        for (const auto& draw_call : pending_draws_) {
            ExecuteDrawCall(command_buffer, draw_call);
        }

        // End dynamic rendering pass (with layout transition to PRESENT_SRC_KHR)
        command_buffer->EndRendering(image);

        // Clear pending draws after processing
        pending_draws_.clear();

        return true;
    }

    void Renderer::FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        // Same as RenderFrame - process pending draws
        RenderFrame(command_buffer, image_index);
    }

    void Renderer::ExecuteDrawCall(IRHICommandBuffer* command_buffer, const DrawCall& draw_call) {
        // Find pipeline and mesh resources
        auto pipeline_it = pipelines_.find(draw_call.pipeline);
        auto mesh_it = meshes_.find(draw_call.mesh);

        if (pipeline_it == pipelines_.end() || mesh_it == meshes_.end()) {
            SPDLOG_WARN("Invalid pipeline or mesh in draw call");
            return;
        }

        const auto& pipeline_resource = pipeline_it->second;
        const auto& mesh_resource = mesh_it->second;

        // Validate pipeline handle
        if (!pipeline_resource.pipeline || !pipeline_resource.pipeline->GetNativeHandle()) {
            SPDLOG_ERROR("Pipeline has invalid native handle");
            return;
        }

        // Get swapchain dimensions for viewport/scissor
        uint32_t width = swapchain_->GetWidth();
        uint32_t height = swapchain_->GetHeight();

        // Set viewport
        command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f);

        // Set scissor
        command_buffer->SetScissor(0, 0, width, height);

        // Bind pipeline
        command_buffer->BindPipeline(pipeline_resource.pipeline->GetNativeHandle());

        // Bind vertex buffer
        command_buffer->BindVertexBuffer(
            0, 
            mesh_resource.vertex_buffer->GetNativeHandle(), 
            0
        );

        // Push model (world) matrix as push constants
        const glm::mat4& world_matrix = draw_call.transform.GetWorldMatrix();
        command_buffer->PushConstants(
            pipeline_resource.pipeline->GetNativePipelineLayout(),
            0x1,  // Vertex shader stage (bit 0 = VK_SHADER_STAGE_VERTEX_BIT)
            0,    // offset
            sizeof(glm::mat4),
            &world_matrix
        );

        // Execute draw command
        if (mesh_resource.index_count > 0 && mesh_resource.index_buffer) {
            // Indexed draw
            command_buffer->BindIndexBuffer(mesh_resource.index_buffer->GetNativeHandle(), 0);
            command_buffer->DrawIndexed(mesh_resource.index_count, 1, 0, 0, 0);
        } else {
            // Non-indexed draw
            command_buffer->Draw(mesh_resource.vertex_count, 1, 0, 0);
        }

        // SPDLOG_DEBUG("Executed draw call: pipeline={}, mesh={}, vertices={}",
        //              draw_call.pipeline, draw_call.mesh, mesh_resource.vertex_count);
    }

    void Renderer::CreateDefaultVertexLayout(RHIVertexBinding& binding, std::vector<RHIVertexAttribute>& attributes) {
        // Default vertex layout matching the Vertex struct in renderer.h
        // struct Vertex { position, color, texcoord, normal }

        binding.binding = 0;
        binding.stride = sizeof(Vertex);
        binding.input_rate = InputRate::Vertex;

        // Position attribute (location 0)
        attributes.push_back({
            .location = 0,
            .binding = 0,
            .offset = offsetof(Vertex, position),
            .format = Format::R32G32B32_SFLOAT
        });

        // Color attribute (location 1)
        attributes.push_back({
            .location = 1,
            .binding = 0,
            .offset = offsetof(Vertex, color),
            .format = Format::R32G32B32_SFLOAT
        });

        // TexCoord attribute (location 2)
        attributes.push_back({
            .location = 2,
            .binding = 0,
            .offset = offsetof(Vertex, texcoord),
            .format = Format::R32G32_SFLOAT
        });

        // Normal attribute (location 3)
        attributes.push_back({
            .location = 3,
            .binding = 0,
            .offset = offsetof(Vertex, normal),
            .format = Format::R32G32B32_SFLOAT
        });
    }
}
